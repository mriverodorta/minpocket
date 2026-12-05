#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
import stat
import struct
import sys
import zipfile
import zlib
from pathlib import Path

native = Path(__file__).resolve().parents[2]
binary, manifest, output = map(Path, sys.argv[1:])
width = height = 96
palette = [0x293755, 0x7DCFFF, 0x5279A8] + [0] * 253
pixels = bytearray(width * height)


def rectangle(x, y, w, h, ink):
    for row in range(y, y + h):
        pixels[row * width + x:row * width + x + w] = bytes([ink]) * w


rectangle(8, 27, 80, 42, 2)
rectangle(11, 30, 74, 36, 0)
rectangle(25, 37, 8, 22, 1)
rectangle(18, 44, 22, 8, 1)
for x, y in ((64, 36), (56, 44), (72, 44), (64, 52)):
    rectangle(x, y, 8, 8, 1)
# MPART3 (T105): transparent outside the controller outline; the RGB keeps the old background for surfaces
# without alpha.
argb = [palette[pixels[i]] | (0xFF000000 if 8 <= i % width < 88 and 27 <= i // width < 69 else 0)
        for i in range(width * height)]
body = struct.pack("<%dI" % len(argb), *argb)
icon = struct.pack("<8sIIII", b"MPART3\0\0", width, height, len(body), zlib.crc32(body)) + body
files = [
    ("manifest.json", manifest.read_bytes(), 0o644),
    ("app", binary.read_bytes(), 0o755),
    ("icon.mps", icon, 0o644),
    ("banner.mps", (manifest.parent / "banner.mps").read_bytes(), 0o644),
    ("licenses/Clay.txt", (native / "vendor/clay/LICENSE.md").read_bytes(), 0o644),
    ("licenses/GPL-2.0.txt", (native / "sdk/COPYING").read_bytes(), 0o644),
    ("licenses/Monogram.txt", (native / "fonts/monogram/upstream-credits.txt").read_bytes(), 0o644),
    ("licenses/Pixelarticons.txt", (native / "vendor/pixelarticons/LICENSE").read_bytes(), 0o644),
]
with zipfile.ZipFile(output, "w") as archive:
    for name, data, mode in files:
        entry = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
        entry.create_system = 3
        entry.external_attr = (stat.S_IFREG | mode) << 16
        archive.writestr(entry, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
