#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Builds Screenshots.app: manifest, app binary, the generated icon and banner (art.py) and the licenses."""
import stat
import sys
import zipfile
from pathlib import Path

import art

native = Path(__file__).resolve().parents[2]
binary, manifest, output = map(Path, sys.argv[1:])
files = [
    ("manifest.json", manifest.read_bytes(), 0o644),
    ("app", binary.read_bytes(), 0o755),
    ("icon.mps", art.icon(), 0o644),
    ("banner.mps", art.banner(), 0o644),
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
