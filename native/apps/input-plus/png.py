#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
import struct
import sys
import zlib
from pathlib import Path


def chunk(name, data):
    return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))


for path in Path(sys.argv[1]).glob("*.ppm"):
    magic, dimensions, depth, pixels = path.read_bytes().split(b"\n", 3)
    width, height = map(int, dimensions.split())
    stride = width * 3
    assert magic == b"P6" and depth == b"255" and len(pixels) == stride * height
    rows = b"".join(b"\x00" + pixels[i:i+stride] for i in range(0, len(pixels), stride))
    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">2I5B", width, height, 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(rows))
    png += chunk(b"IEND", b"")
    path.with_suffix(".png").write_bytes(png)
