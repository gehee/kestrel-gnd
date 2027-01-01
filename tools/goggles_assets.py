#!/usr/bin/env python3
"""The UI's assets as the DJI Goggles 3's mod carries them (KESTREL_HAL=goggles3).

    goggles_assets.py UI_ASSETS OUTDIR

UI_ASSETS is what cmake/ui_idle_assets.cmake baked (1920x1080 and menu-fonts).
A TinkerGlass mod installs its files in one directory and may take 32 MB with
everything, so OUTDIR is flat and each file is packed: the idle scenes a theme
at a time (version 3, ui_lvgl/idle_scene.cpp), the rest whole ("KUIZ",
ui_lvgl/asset_file.hpp). Python's own library alone; the same input gives the
same bytes.
"""
import argparse
import struct
import sys
import zlib
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path


def packed(data: bytes) -> bytes:
    return b"KUIZ" + struct.pack("<I", len(data)) + zlib.compress(data, 9)


def plane(pixels: bytes, w: int, h: int, c: int) -> bytes:
    """One colour, each pixel less the mean of its left and upper neighbours."""
    out = bytearray(w * h)
    above = bytes(w)
    for y in range(h):
        row = pixels[y * w * 4 + c:(y + 1) * w * 4 + c:4][:w]
        left = bytes(1) + row[:-1]
        out[y * w:(y + 1) * w] = bytes([(p - ((a + b) >> 1)) & 255 for p, a, b in zip(row, left, above)])
        above = row
    return bytes(out)


def squeezed(pixels: bytes, w: int, h: int) -> bytes:
    return zlib.compress(b"".join(plane(pixels, w, h, c) for c in range(3)), 9)


def scenes(data: bytes) -> bytes:
    magic, version, w, h, themes = struct.unpack_from("<4s4I", data)
    if magic != b"KUIB" or version != 1:
        sys.exit("idle-scenes.kui: not version 1")
    size = w * h * 4
    if len(data) != 20 + themes * (32 + size):
        sys.exit("idle-scenes.kui: wrong length")
    out = [struct.pack("<4s4I", b"KUIB", 3, w, h, themes)]
    at = [20 + i * (32 + size) for i in range(themes)]
    pixels = [data[a + 32:a + 32 + size] for a in at]
    if any(p[3::4].count(255) != w * h for p in pixels):
        sys.exit("idle-scenes.kui: a pixel is not opaque")
    with ProcessPoolExecutor() as pool:   # some seconds a theme
        for a, z in zip(at, pool.map(squeezed, pixels, [w] * themes, [h] * themes)):
            out += [data[a:a + 32], struct.pack("<I", len(z)), z]
    return b"".join(out)


def main() -> None:
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("assets", type=Path)
    p.add_argument("out", type=Path)
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    screen = a.assets / "1920x1080"
    files = {f.name: f for f in sorted(screen.iterdir()) if f.is_file()}
    files.update({f.name: f for f in sorted((a.assets / "menu-fonts").glob("font-*.kuf"))})
    total = 0
    for name, f in files.items():
        data = f.read_bytes()
        if name == "idle-scenes.kui":
            data = scenes(data)
        elif f.suffix in (".kui", ".kuf"):
            data = packed(data)
        (a.out / name).write_bytes(data)
        total += len(data)
    print(f"{len(files)} assets, {total / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
