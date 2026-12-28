"""Create a self-contained, relocatable Windows x64 desktop distribution."""
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import sys
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED

import redist
import onefile
from dependency_sources import CACHE, RECIPE_CACHE, digest
from runtime import BUILD, ROOT, SDK, LIB, metadata, package_of, plugin_files, referenced_files

VERSION = re.search(r"project\(MYGIS VERSION ([0-9.]+)", (ROOT / "CMakeLists.txt").read_text("utf-8"))[1]
APP = f"MYGIS-{VERSION}-Windows-x64"
SOURCE_BUNDLE = "MYGIS-dependency-sources.zip"


def write_info(target: Path, value: str):
    target.write_bytes((value.rstrip().replace("\r\n", "\n") + "\n").replace("\n", "\r\n").encode("utf-8-sig"))


def copy_files(folder: Path):
    app = folder / "app"
    app.mkdir(parents=True)
    runtime = redist.redist()
    plugins = plugin_files()
    paths, _ = referenced_files(BUILD / "bin/MYGIS.exe", plugins, runtime)
    if set(paths).intersection(redist.CRT) != redist.CRT:
        raise RuntimeError("Re-evaluate VC143 dependencies before packaging")
    records, owners = metadata()
    locked = {s.split("#")[1]: s.split("#")[0]
              for s in (ROOT / "sdk-win-64.lock").read_text("utf-8").splitlines() if s.startswith("https://")}
    packages = {}
    for key, source in paths.items():
        target = app / plugins.get(source, source.name)
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(source, target)
        if key in redist.CRT:
            if not source.is_relative_to(runtime):
                raise ValueError("Expected MSVC REDIST rather than an SDK-local runtime")
            name = "Microsoft.VC143.Redist"
            pkg = {"name": name, "version": redist.VERSION, "license": "Microsoft Visual Studio 2022 REDIST",
                   "url": redist.URL, "sha256": redist.SHA}
        else:
            name = package_of(source, owners)
            if name == "MYGIS" and key == "mygis.exe":
                continue
            pkg = dict(records[name])
            # Offline SDK installations have file: URLs that are private to the build machine.
            pkg["url"] = locked[pkg["sha256"]]
        if name not in packages:
            packages[name] = {k: pkg[k] for k in ("name", "version", "license", "url", "sha256")}
            packages[name]["files"] = []
        packages[name]["files"].append(target.relative_to(folder).as_posix())
    for name in ("proj", "gdal"):
        shutil.copytree(LIB / "share" / name, app / "share" / name)
    shutil.copy2(LIB / "lib/gdalplugins/drivers.ini", app / "gdalplugins")
    (app / "translations").mkdir()
    shutil.copy2(LIB / "share/qt6/translations/qtbase_zh_CN.qm", app / "translations")
    (app / "qt.conf").write_text("[Paths]\nPrefix=.\nPlugins=plugins\nTranslations=translations\n", "utf-8")
    shutil.copy2(BUILD / "bin/mygis_launcher.exe", folder / "MYGIS.exe")
    shutil.copy2(ROOT / "LICENSE", folder / "LICENSE")
    write_info(folder / "使用说明.txt", (ROOT / "third_party/使用说明.txt").read_text("utf-8"))
    notices = folder / "notices"
    notices.mkdir()
    for name, record in sorted(packages.items()):
        record["files"].sort()
        if name == "Microsoft.VC143.Redist":
            continue
        if name == "libsqlite":
            (notices / name).mkdir()
            shutil.copy2(CACHE / "qt-licenses/qtbase/LICENSES/blessing.txt", notices / name)
            continue
        meta = records[name]
        package = f"{name}-{meta['version']}-{meta['build']}"
        licenses = RECIPE_CACHE / package / "info/licenses"
        if not licenses.is_dir() or not any(f.is_file() for f in licenses.rglob("*")):
            raise RuntimeError("Missing license for " + name)
        shutil.copytree(licenses, notices / name)
    shutil.copytree(CACHE / "qt-licenses", notices / "qt-licenses")
    shutil.copy2(ROOT / "third_party/NOTICE.md", notices)
    bundle = CACHE / SOURCE_BUNDLE
    sources = json.loads((ROOT / "third_party/sources.json").read_text("utf-8"))
    for name, info in sources.items():
        if packages[name]["version"] != info["version"]:
            raise RuntimeError("Mismatched source notice for " + name)
    description = {"version": VERSION, "source_bundle": bundle.name, "source_bundle_sha256": digest(bundle),
                   "components": [packages[n] for n in sorted(packages)]}
    out = json.dumps(description, indent=2, ensure_ascii=False) + "\n"
    (notices / "components.json").write_text(out, encoding="utf-8")
    print(f"{len(paths)} application binaries, {len(packages)} third-party packages", flush=True)


def checksum(path: Path) -> str:
    return f"{digest(path)}  {path.name}\n"


def publish(folder: Path, dest: Path):
    standalone = dest / (APP + ".exe")
    onefile.pack(folder, standalone, VERSION)
    print(f"{standalone}  {standalone.stat().st_size} bytes", flush=True)
    archive = dest / (APP + ".zip")
    with ZipFile(archive, "x", compression=ZIP_DEFLATED, compresslevel=7) as z:
        for f in sorted(folder.rglob("*")):
            if f.is_file():
                z.write(f, f.relative_to(folder.parent).as_posix())
    with ZipFile(archive) as z:
        broken = z.testzip()
        if broken:
            raise RuntimeError(f"Corrupt archive member {broken}")
    source = dest / SOURCE_BUNDLE
    try:
        os.link(CACHE / SOURCE_BUNDLE, source)
    except OSError:
        shutil.copy2(CACHE / SOURCE_BUNDLE, source)
    with ZipFile(source) as z:
        if z.testzip():
            raise RuntimeError("Corrupt source archive")
    (dest / "SHA256SUMS.txt").write_bytes(
        (checksum(standalone) + checksum(archive) + checksum(source)).encode("ascii"))
    print(f"{archive}  {archive.stat().st_size} bytes")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, default=ROOT / "dist" / VERSION)
    parser.add_argument("--stage-only", action="store_true")
    opt = parser.parse_args()
    dest = opt.output.resolve()
    if dest.exists() and any(dest.iterdir()):
        raise ValueError("Select an empty output folder. Previous builds are never deleted automatically.")
    folder = dest / APP
    copy_files(folder)
    if not opt.stage_only:
        publish(folder, dest)
    print(folder)


if __name__ == "__main__":
    main()

