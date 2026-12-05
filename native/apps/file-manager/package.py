#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
import json
import stat
import struct
import sys
import zipfile
import zlib
from pathlib import Path

here = Path(__file__).resolve().parent
native = here.parents[1]
binary, manifest, output = map(Path, sys.argv[1:])

def default_icon():
    width, height = 240, 144
    palette = [0x293755, 0x7DCFFF, 0x5279A8] + [0] * 253
    pixels = bytearray(width * height)
    shape = bytearray(width * height)
    for y in range(39, 107):
        for x in range(60, 180):
            if y < 52 and x >= 111:
                continue
            edge = x < 64 or x >= 176 or y >= 103 or y < 43 or (52 <= y < 56 and x >= 111)
            pixels[y * width + x] = 1 if edge else 2
            shape[y * width + x] = 1
    # MPART3 (T105): transparent around the folder; the RGB keeps the old background for surfaces without alpha.
    argb = [palette[i] | (0xFF000000 if inside else 0) for i, inside in zip(pixels, shape)]
    body = struct.pack("<%dI" % len(argb), *argb)
    return struct.pack("<8sIIII", b"MPART3\0\0", width, height, len(body), zlib.crc32(body)) + body


files = [
    ("manifest.json", manifest.read_bytes(), 0o644),
    ("app", binary.read_bytes(), 0o755),
]
metadata = json.loads(files[0][1])
for field in ("icon", "banner"):
    name = metadata.get(field)
    if name:
        data = default_icon() if name == "icon.mps" else (manifest.parent / name).read_bytes()
        files.append((name, data, 0o644))
files.extend([
    ("licenses/Clay.txt", (native / "vendor/clay/LICENSE.md").read_bytes(), 0o644),
    ("licenses/GPL-2.0.txt", (native / "sdk/COPYING").read_bytes(), 0o644),
    ("licenses/Monogram.txt", (native / "fonts/monogram/upstream-credits.txt").read_bytes(), 0o644),
    ("licenses/Pixelarticons.txt", (native / "vendor/pixelarticons/LICENSE").read_bytes(), 0o644),
])

with zipfile.ZipFile(output, "w") as archive:
    for name, data, mode in files:
        entry = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
        entry.create_system = 3
        entry.external_attr = (stat.S_IFREG | mode) << 16
        archive.writestr(entry, data, compress_type=zipfile.ZIP_DEFLATED, compresslevel=9)
