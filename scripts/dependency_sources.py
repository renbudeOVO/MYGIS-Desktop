"""Prepare exact source archives and matching conda-forge recipes for redistribution."""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import shutil
import tarfile
from concurrent.futures import ThreadPoolExecutor
from urllib.request import urlopen
from zipfile import ZipFile, ZIP_STORED, ZIP_DEFLATED

from runtime import ROOT, SDK, metadata

SOURCES = ROOT / "third_party/sources.json"
CACHE = Path(os.environ.get("MYGIS_RELEASE_CACHE", ROOT / ".local")) / "sources"
RECIPE_CACHE = Path(os.environ.get("MYGIS_CACHE", ROOT / ".conda-cache"))
RECORDS, _ = metadata()


def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        while block := stream.read(1024*1024):
            h.update(block)
    return h.hexdigest()


def fetch(item):
    name, desc = item
    pkg = RECORDS[name]
    if pkg["version"] != desc["version"]:
        raise ValueError(f"Update third_party/sources.json for {name} {pkg['version']}")
    path = CACHE / desc["urls"][0].split("/")[-1]
    if not path.is_file() or digest(path) != desc["sha256"]:
        tmp = path.with_suffix(path.suffix + ".partial")
        for url in desc["urls"]:
            print("Fetching", url, flush=True)
            if not url.startswith("https://"):
                raise ValueError("Expected an HTTPS URL")
            try:
                with urlopen(url, timeout=125) as src, tmp.open("wb") as target:
                    shutil.copyfileobj(src, target, 1024*1024)
                if digest(tmp) != desc["sha256"]:
                    raise ValueError("Source hash mismatch")
                tmp.replace(path)
                break
            except (OSError, ValueError) as exc:
                print(str(exc), flush=True)
        else:
            raise RuntimeError(f"Could not obtain verified {name} source")
    print("Verified", name, path.stat().st_size, flush=True)
    return name, path


def recipe(name: str) -> Path:
    record = RECORDS[name]
    directory = RECIPE_CACHE / f"{name}-{record['version']}-{record['build']}" / "info/recipe"
    if not directory.is_dir():
        raise RuntimeError(f"Missing conda-forge recipe: {name}")
    return directory


def qt_licenses(archive: Path) -> Path:
    output = CACHE / "qt-licenses"
    output.mkdir(exist_ok=True)
    with tarfile.open(archive, mode="r|xz") as files:
        for item in files:
            if not item.isfile():
                continue
            parts = item.name.split("/")
            if len(parts) < 3 or parts[1] not in {"qtbase", "qtsvg", "qttranslations"}:
                continue
            if ("LICENSES" not in parts and not parts[-1].upper().startswith(("LICENSE", "COPYING", "NOTICE"))
                    and parts[-1] != "qt_attribution.json"):
                continue
            if not all(part and part not in {".", ".."} and "\\" not in part and ":" not in part for part in parts):
                raise ValueError("Invalid source entry")
            destination = output.joinpath(*parts[1:])
            destination.parent.mkdir(exist_ok=True, parents=True)
            destination.write_bytes(files.extractfile(item).read())
    if not list(output.rglob("GPL-3.0*.txt")):
        raise RuntimeError("Qt GPL text is missing")
    return output


def main():
    CACHE.mkdir(exist_ok=True, parents=True)
    inputs = json.loads(SOURCES.read_text(encoding="utf-8"))
    with ThreadPoolExecutor(4) as pool:
        results = dict(pool.map(fetch, inputs.items()))
    bundle = CACHE / "MYGIS-dependency-sources.zip"
    # Previous distributions may share the old file via a hard link.
    temporary = bundle.with_suffix(".zip.partial")
    with ZipFile(temporary, "w", compression=ZIP_DEFLATED) as z:
        z.write(SOURCES, SOURCES.name)
        for name, archive in results.items():
            z.write(archive, f"{name}/{archive.name}", compress_type=ZIP_STORED)
            folder = recipe(name)
            for f in sorted(folder.rglob("*")):
                if f.is_file():
                    z.write(f, name + "/recipe/" + f.relative_to(folder).as_posix())
    temporary.replace(bundle)
    print("Source bundle", bundle, bundle.stat().st_size, flush=True)
    directory = qt_licenses(results["qt6-main"])
    print("Qt notices:", len(list(directory.rglob("*"))), flush=True)


if __name__ == "__main__":
    main()

