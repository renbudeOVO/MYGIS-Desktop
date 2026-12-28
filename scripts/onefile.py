"""Package the portable directory as a Windows resource, using the OS compression API.

Format read by src/windows/bundle.h: magic, SHA-256 of the following bytes,
three version numbers, file count and a sequence of independently compressed files.
The inner SHA-256 values protect against incomplete writes, not publisher identity.
"""
from __future__ import annotations

import ctypes as c
import hashlib
import shutil
import struct
from pathlib import Path
from ctypes import wintypes as w


def function(lib, name, result, *args):
    fn = getattr(lib, name)
    fn.restype = result
    fn.argtypes = args
    return fn


cabinet = c.WinDLL("cabinet.dll", use_last_error=True)
kernel = c.WinDLL("kernel32.dll", use_last_error=True)
create = function(cabinet, "CreateCompressor", w.BOOL, w.DWORD, c.c_void_p, c.POINTER(w.HANDLE))
compress = function(cabinet, "Compress", w.BOOL, w.HANDLE, c.c_void_p, c.c_size_t,
                    c.c_void_p, c.c_size_t, c.POINTER(c.c_size_t))
close = function(cabinet, "CloseCompressor", w.BOOL, w.HANDLE)
begin = function(kernel, "BeginUpdateResourceW", w.HANDLE, w.LPCWSTR, w.BOOL)
update = function(kernel, "UpdateResourceW", w.BOOL, w.HANDLE, c.c_void_p, c.c_void_p,
                  w.WORD, c.c_void_p, w.DWORD)
finish = function(kernel, "EndUpdateResourceW", w.BOOL, w.HANDLE, w.BOOL)
LZMS = 5
RT_RCDATA = 10
RUNTIME_ID = 411


def encode(src: bytes) -> tuple[int, bytes]:
    if len(src) < 512:
        return 0, src
    handle = w.HANDLE()
    if not create(LZMS, None, c.byref(handle)):
        raise c.WinError(c.get_last_error())
    try:
        size = c.c_size_t()
        compress(handle, src, len(src), None, 0, c.byref(size))
        if not size.value or c.get_last_error() != 122:  # ERROR_INSUFFICIENT_BUFFER
            raise c.WinError(c.get_last_error())
        result = c.create_string_buffer(size.value)
        if not compress(handle, src, len(src), result, len(result), c.byref(size)):
            raise c.WinError(c.get_last_error())
        if size.value >= len(src):
            return 0, src
        return LZMS, result[:size.value]
    finally:
        close(handle)


def payload(folder: Path, version: str) -> bytes:
    files = sorted(path for path in folder.rglob("*") if path.is_file())
    body = bytearray(struct.pack("<4I", *map(int, version.split(".")), len(files)))
    seen = set()
    for path in files:
        relative = path.relative_to(folder).as_posix()
        name = relative.encode("utf-8")
        if len(name) > 1024 or relative.casefold() in seen or path.is_symlink():
            raise ValueError(f"Cannot package {relative}")
        seen.add(relative.casefold())
        raw = path.read_bytes()
        method, data = encode(raw)
        body.extend(struct.pack("<4I", len(name), len(raw), len(data), method))
        body.extend(hashlib.sha256(raw).digest())
        body.extend(name)
        body.extend(data)
    return b"MYGIS2PK" + hashlib.sha256(body).digest() + body


def pack(folder: Path, target: Path, version: str):
    if target.exists():
        raise FileExistsError(target)
    print("Compressing the portable runtime into a Windows application resource...", flush=True)
    data = payload(folder, version)
    shutil.copyfile(folder / "MYGIS.exe", target)
    handle = begin(str(target), False)
    if not handle:
        raise c.WinError(c.get_last_error())
    if not update(handle, RT_RCDATA, RUNTIME_ID, 0, data, len(data)):
        code = c.get_last_error()
        finish(handle, True)
        raise c.WinError(code)
    if not finish(handle, False):
        raise c.WinError(c.get_last_error())
    if target.read_bytes().count(data) != 1:
        raise RuntimeError("The embedded Windows resource failed verification")
