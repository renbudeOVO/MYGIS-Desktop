"""Build the Chinese offline tutorial using the actual UI and export tests."""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import tempfile
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[1]
DOCS = ROOT / "docs"
TEMPLATE = DOCS / "offline"
VERSION = re.search(r"project\(MYGIS VERSION ([0-9.]+)", (ROOT / "CMakeLists.txt").read_text("utf-8"))[1]
PREFIX = f"MYGIS-{VERSION}-Guide-zh-CN"
DOWNLOADS = f"https://github.com/renbudeOVO/MYGIS-Desktop/releases/download/v{VERSION}/"
# Only the simulated city and the files named below are eligible for export.
SAMPLES = {
    "地形对照.png": "layout/terrain-plate.png",
    "青屿湾双页图册.pdf": "layout/practice.pdf",
    "四个公园分区图.pdf": "series/parks.pdf",
    "平面与立体地形对照.mylayout": "layout/dual.mylayout",
    "公交与局部放大.pdf": "layout/custom.pdf",
    "公交与局部放大.svg": "layout/custom.svg",
}


def render(folder: Path) -> None:
    build = ROOT / os.getenv("MYGIS_BUILD", "build")
    lib = ROOT / os.getenv("MYGIS_SDK", ".sdk") / "Library"
    env = os.environ.copy()
    for key in ("MYGIS_TEST_DATA", "MYGIS_PUBLIC_FIXTURES", "MYGIS_STRESS"):
        env.pop(key, None)
    # The Windows platform plugin loads Chinese system fonts even for hidden test windows.
    env.update(
        PATH=os.pathsep.join([str(lib / "bin"), str(lib.parent), env["PATH"]]),
        QT_PLUGIN_PATH=str(lib / "lib/qt6/plugins"),
        QT_QPA_PLATFORM="windows",
        GDAL_DATA=str(lib / "share/gdal"),
        GDAL_DRIVER_PATH=str(lib / "lib/gdalplugins"),
        PROJ_DATA=str(lib / "share/proj"),
        PROJ_LIB=str(lib / "share/proj"),
        PROJ_NETWORK="OFF",
    )
    for suite in ("studio", "layout", "series"):
        subprocess.run([build / "bin" / f"{suite}_tests.exe", folder / suite],
                       env=env, check=True, timeout=240)


def make_index(data: dict) -> str:
    entries = {e["id"]: e for e in data["entries"]}
    groups = data["groups"]
    tools = [key for g in groups for key in g["ids"]]
    if (data["version"] != VERSION or not tools or len(tools) != len(set(tools))
            or set(tools) != set(entries) or len(entries) != len(data["entries"])):
        raise ValueError("The application version or tool registry does not match.")
    commands = sum(i.startswith("@") for i in tools)
    lines = [
        f"# MYGIS {VERSION} 工具索引",
        "",
        f"按 **Ctrl+K** 输入表格中的名称，或选「工具分类」浏览。{len(groups)} 类共 {len(entries)} 个入口，"
        f"包括 {len(entries) - commands} 个工具和 {commands} 个地图与工程操作。"
        "表中有些操作会直接切换模式或打开面板。需要操作示范时按 **F1**。",
        "",
        "[第一张打印地图](STUDIO.md) · [空间分析练习](ANALYSIS.md) · "
        f"[下载可搜索的离线图解]({DOWNLOADS}{PREFIX}.zip) · [返回首页](../README.md)",
        "",
        "| 按用途找 | 常见问题 | 数量 |", "| --- | --- | ---: |",
    ]
    for group in groups:
        lines.append(f"| [{group['name']}](#group-{group['id']}) | {group['hint']} | {len(group['ids'])} |")
    for group in groups:
        lines.extend(["", f'<a id="group-{group["id"]}"></a>', "", f"## {group['name']}", "",
                      "| 搜索名称 | 用来做什么 |", "| --- | --- |"])
        for key in group["ids"]:
            row = entries[key]
            desc = row["desc"].replace("|", "\\|").replace("\n", " ")
            lines.append(f"| {row['name']} | {desc} |")
    return "\n".join(lines) + "\n"


def assemble(folder: Path, output: Path, refresh: bool) -> None:
    data = json.loads((folder / "studio/tool-index.json").read_text("utf-8"))
    lessons = json.loads((TEMPLATE / "lessons.json").read_text("utf-8"))
    md = make_index(data)
    if not set(lessons["aliases"]).issubset({e["id"] for e in data["entries"]}):
        raise ValueError("Unknown tool in search aliases")
    index = DOCS / "TOOLS.md"
    if refresh:
        index.write_text(md, encoding="utf-8", newline="\n")
    elif not index.is_file() or index.read_text("utf-8") != md:
        raise ValueError("Update docs/TOOLS.md with --write-index and review the diff.")

    html = (TEMPLATE / "index.html.in").read_text("utf-8")
    html = html.replace("{{version}}", VERSION).replace("{{assets}}", DOWNLOADS)
    values = {**lessons, "entries": data["entries"], "groups": data["groups"]}
    script = "".join(f"const {k} = {json.dumps(v, ensure_ascii=False)};\n" for k, v in values.items())
    static = {"guide.js": TEMPLATE / "guide.js", "style.css": TEMPLATE / "style.css",
              **{name: folder / path for name, path in SAMPLES.items()}}
    images = {name for c in lessons["chapters"] for name, _ in c["img"]} | {"home"}
    for name in images:
        if not re.fullmatch("[a-z0-9-]+", name):
            raise ValueError(name)
        static[f"界面/{name}.png"] = folder / "studio" / f"{name}.png"
    files = {f"示例与图解/{k}": p.read_bytes() for k, p in static.items()}
    files["示例与图解/content.js"] = script.encode("utf-8")
    files["示例与图解/LICENSE"] = (ROOT / "LICENSE").read_bytes()
    files["从这里开始.html"] = html.encode("utf-8")
    for link in re.findall(r'(?:src|href)="([^"]+)"', html):
        if not link.startswith(("#", DOWNLOADS)) and link.partition("#")[0] not in files:
            raise ValueError(f"Missing tutorial file: {link}")
    output.mkdir(exist_ok=True, parents=True)
    package = output / f"{PREFIX}.zip"
    with ZipFile(package, "x", compression=ZIP_DEFLATED, compresslevel=7) as archive:
        for name, content in sorted(files.items()):
            archive.writestr(f"{PREFIX}/{name}", content)
    with ZipFile(package) as archive:
        if archive.testzip() is not None:
            raise ValueError("Guide ZIP failed verification")
    print(f"{package}  {len(files)} files, {len(images)} screenshots")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path, help="Directory for the new guide ZIP")
    parser.add_argument("--write-index", action="store_true", help="Regenerate docs/TOOLS.md")
    parser.add_argument("--assets", type=Path, help="Reuse reviewed studio, layout and series test output")
    options = parser.parse_args()
    if options.assets:
        assemble(options.assets, options.output, options.write_index)
    else:
        with tempfile.TemporaryDirectory(prefix="mygis-guide-") as temp:
            render(Path(temp))
            assemble(Path(temp), options.output, options.write_index)
