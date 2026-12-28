"""Inspect the Windows runtime linked by the desktop build, without relying on PATH."""
from __future__ import annotations

import json
import sys
import os
from collections import defaultdict
from pathlib import Path
from typing import Iterable

ROOT = Path(__file__).resolve().parents[1]
SDK = Path(os.environ.get("MYGIS_SDK", ROOT / ".sdk"))
LIB = SDK / "Library"
BUILD = Path(os.environ.get("MYGIS_BUILD", ROOT / "build"))
if not BUILD.is_absolute():
    BUILD = ROOT / BUILD
sys.path.insert(0, str(ROOT / ".local" / "pack-tools"))
import pefile


def imports(path: Path) -> set[str]:
    image = pefile.PE(str(path), fast_load=True)
    try:
        image.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"]])
        return {
            entry.dll.decode("ascii").casefold()
            for entry in getattr(image, "DIRECTORY_ENTRY_IMPORT", [])
        }
    finally:
        image.close()


def referenced_files(app: Path, plugins: Iterable[Path], prebuilt: Path | None = None):
    binaries = {f.name.casefold(): f for f in SDK.glob("*.dll")}
    binaries.update({f.name.casefold(): f for f in (LIB / "bin").glob("*.dll")})
    if prebuilt:
        binaries.update({f.name.casefold(): f for f in prebuilt.glob("*.dll")})
    queue = [app, *plugins]
    paths = {}
    links = defaultdict(set)
    missing = set()
    while queue:
        current = queue.pop()
        key = current.name.casefold()
        if key in paths:
            continue
        paths[key] = current
        for name in imports(current):
            if name.startswith(("api-ms-", "ext-ms-")) or name == "ucrtbase.dll":
                continue
            links[name].add(key)
            if name in binaries:
                queue.append(binaries[name])
            elif not (Path(os.environ["WINDIR"]) / "System32" / name).is_file():
                missing.add(name)
            elif name.startswith(("msvcp1", "vcruntime1", "concrt1", "vcomp1")):
                missing.add(name)
    if missing:
        raise RuntimeError("Unresolved runtime libraries: " + ", ".join(sorted(missing)))
    return paths, links


def metadata():
    distribution = {}
    owners = {}
    for path in (SDK / "conda-meta").glob("*.json"):
        pkg = json.loads(path.read_text(encoding="utf-8"))
        distribution[pkg["name"]] = pkg
        for name in pkg["files"]:
            owners[name.replace("\\", "/").casefold()] = pkg["name"]
    return distribution, owners


def package_of(path: Path, owners: dict) -> str:
    if path.is_relative_to(SDK):
        return owners.get(path.relative_to(SDK).as_posix().casefold(), "Unknown")
    return "MYGIS"


def plugin_files():
    files = {}
    qt = LIB / "lib/qt6/plugins"
    for name in ("platforms/qwindows.dll", "imageformats/qjpeg.dll", "imageformats/qico.dll",
                 "imageformats/qsvg.dll", "iconengines/qsvgicon.dll"):
        files[qt / name] = "plugins/" + name
    for f in (LIB / "lib/gdalplugins").glob("*.dll"):
        files[f] = "gdalplugins/" + f.name
    return files


if __name__ == "__main__":
    plugins = plugin_files()
    paths, links = referenced_files(BUILD / "bin/MYGIS.exe", plugins)
    records, owners = metadata()
    print(f"{len(paths)} binaries, {sum(f.stat().st_size for f in paths.values()) / 1024 ** 2:.1f} MiB")
    for key, value in sorted(paths.items()):
        package = package_of(value, owners)
        print(f"{value.name}  {package}  {records.get(package, {}).get('license', '')}  via {', '.join(sorted(links[key]))[:95]}")

