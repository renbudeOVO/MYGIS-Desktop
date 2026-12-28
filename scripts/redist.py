"""Fetch only the unmodified x64 VC143 CRT/OpenMP REDIST payload from VS 2022."""
from pathlib import Path
import hashlib
import os
import shutil
from subprocess import run
from urllib.request import urlopen
from zipfile import ZipFile

from runtime import ROOT

SHA = "4aaf54db0bfc9435f7c3660e1a00237a4b556042bfeea64bde44c2e0194e6ee5"
FILENAME = "Microsoft.VC.14.44.17.14.CRT.Redist.X64.base.vsix"
URL = ("https://download.visualstudio.microsoft.com/download/pr/"
       f"45d3b8dd-bced-4b37-9974-142f748d710c/{SHA}/{FILENAME}")
CRT = {"msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll",
       "vcruntime140.dll", "vcruntime140_1.dll", "vcomp140.dll"}
VERSION = "14.44.35211.0"


def redist() -> Path:
    target = Path(os.environ.get("MYGIS_RELEASE_CACHE", ROOT / ".local")) / "msvc-redist"
    target.mkdir(exist_ok=True, parents=True)
    archive = target.parent / FILENAME
    if not archive.exists():
        with urlopen(URL, timeout=60) as response:
            content = response.read()
        if hashlib.sha256(content).hexdigest() != SHA:
            raise ValueError("Invalid Microsoft redist package checksum")
        archive.write_bytes(content)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != SHA:
        raise ValueError("Unexpected redist SHA-256")
    with ZipFile(archive) as z:
        for name in sorted(CRT):
            family = "OpenMP" if name.startswith("vcomp") else "CRT"
            member = f"Contents/VC/Redist/MSVC/14.44.35112/x64/Microsoft.VC143.{family}/{name}"
            (target / name).write_bytes(z.read(member))
    verify = r"""
    $ErrorActionPreference='Stop'
    Import-Module Microsoft.PowerShell.Security -ErrorAction Stop
    $files = Get-ChildItem -LiteralPath $env:REDIST_FOLDER -Filter *.dll -File
    if ($files.Count -ne 6) { throw 'Unexpected REDIST files' }
    foreach ($file in $files) {
        $signature = Get-AuthenticodeSignature -LiteralPath $file.FullName
        if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notmatch 'O=Microsoft Corporation,') {
            throw "Invalid Microsoft signature: $file"
        }
        if ($file.VersionInfo.ProductVersion -ne $env:REDIST_VERSION) { throw "Wrong version: $file" }
    }
    """
    powershell = shutil.which("pwsh.exe") or Path(os.environ["SystemRoot"]) / "System32/WindowsPowerShell/v1.0/powershell.exe"
    run([powershell, "-NoProfile", "-NonInteractive", "-Command", verify], check=True,
        env={**os.environ, "REDIST_FOLDER": str(target), "REDIST_VERSION": VERSION,
             "PSMODULEPATH": str(Path(powershell).parent / "Modules")})
    return target


if __name__ == "__main__":
    print(redist())

