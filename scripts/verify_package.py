#!/usr/bin/env python3
"""Structural checks for the staged PS4 app and generated PKG."""
from pathlib import Path
import os
import struct
import sys
from PIL import Image

EXPECTED = {
    "APP_TYPE": 1,
    "CATEGORY": "gd",
    "CONTENT_ID": "IV0000-LUNA00001_00-LUNAPULSE0000000",
    "TITLE": "LunaPulse",
    "TITLE_ID": "LUNA00001",
    "VERSION": os.environ.get("APP_VERSION", "1.00"),
}

def read_sfo(path: Path) -> dict:
    data = path.read_bytes()
    if len(data) < 20 or data[:4] != b"\x00PSF":
        raise SystemExit("param.sfo has an invalid PSF header")
    key_off, data_off, count = struct.unpack_from("<III", data, 8)
    values = {}
    for i in range(count):
        entry = 20 + i * 16
        key_rel, fmt, length, max_len, data_rel = struct.unpack_from("<HHIII", data, entry)
        key_start = key_off + key_rel
        key_end = data.index(b"\x00", key_start)
        key = data[key_start:key_end].decode("utf-8")
        raw = data[data_off + data_rel:data_off + data_rel + length]
        if fmt == 0x0404:
            value = int.from_bytes(raw[:4], "little", signed=False)
        elif fmt in (0x0204, 0x0004):
            value = raw.rstrip(b"\x00").decode("utf-8")
        else:
            value = raw
        values[key] = value
    return values

def main() -> None:
    if len(sys.argv) != 3:
        raise SystemExit("usage: verify_package.py <staging-directory> <pkg-file>")
    stage, pkg = Path(sys.argv[1]), Path(sys.argv[2])
    required = ["eboot.bin", "sce_sys/param.sfo", "sce_sys/icon0.png", "sce_sys/pic0.png", "sce_module/libc.prx", "sce_module/libSceFios2.prx", "assets/fonts/InterVariable.ttf", "assets/fonts/OFL.txt"]
    forbidden = [stage / "web"]
    for path in forbidden:
        if path.exists():
            raise SystemExit(f"Non-native frontend assets must not be included in the PS4 package: {path}")
    for path in stage.rglob("*"):
        if path.is_file() and path.suffix.lower() in {".html", ".htm", ".js", ".css"}:
            raise SystemExit(f"Browser frontend file is forbidden in the PS4 package: {path.relative_to(stage)}")
    for rel in required:
        p = stage / rel
        if not p.is_file() or p.stat().st_size == 0:
            raise SystemExit(f"Missing or empty package input: {rel}")
    for rel, dims in (("sce_sys/icon0.png", (512, 512)), ("sce_sys/pic0.png", (1920, 1080))):
        with Image.open(stage / rel) as im:
            if im.format != "PNG" or im.mode != "RGB" or im.size != dims:
                raise SystemExit(f"Invalid {rel}: format={im.format}, mode={im.mode}, size={im.size}")
    font_data = (stage / "assets/fonts/InterVariable.ttf").read_bytes()
    if not font_data.startswith(bytes((0x00, 0x01, 0x00, 0x00))):
        raise SystemExit("Inter font asset is not a TrueType font")
    sfo = read_sfo(stage / "sce_sys/param.sfo")
    for key, expected in EXPECTED.items():
        if sfo.get(key) != expected:
            raise SystemExit(f"SFO mismatch for {key}: expected {expected!r}, got {sfo.get(key)!r}")
    if not pkg.is_file() or pkg.stat().st_size < 4096:
        raise SystemExit("PKG missing or implausibly small")
    with pkg.open("rb") as stream:
        header = stream.read(0x20)
    if header[:4] != bytes((0x7F, 0x43, 0x4E, 0x54)):
        raise SystemExit(f"Unexpected PS4 PKG magic: {header[:4].hex()}")
    print(f"Package structure checks passed: {pkg} ({pkg.stat().st_size} bytes)")
    print("Native-only package validated: no browser assets; required runtime PRX modules, SFO identity, eboot, icon0 (512x512 RGB), and pic0 (1920x1080 RGB) present.")
    print("Note: structural validation does not emulate a PS4 or prove launch compatibility.")

if __name__ == "__main__":
    main()
