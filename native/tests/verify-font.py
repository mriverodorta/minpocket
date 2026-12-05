#!/usr/bin/env python3
"""Compare every embedded row against the original creator's Monogram data."""
import json
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[2]
source = json.loads((root / "native/fonts/monogram/monogram-bitmap.json").read_text())
subprocess.run([sys.executable, str(root / "native/fonts/monogram/generate.py"), "--check"], check=True)
data = subprocess.check_output([sys.argv[1], "--dump"])
assert len(data) == 8596 * 12
for character, rows in source.items():
    offset = ord(character) * 12
    assert data[offset:offset + 12] == bytes(rows), repr(character)
print(f"All {len(source)} Monogram glyphs match the original twelve-row bitmaps.")
