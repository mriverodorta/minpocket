#!/usr/bin/env python3
"""Check native output against pixel hashes frozen from the approved preview."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[2]
reference = json.loads((root / "design/themes/minpocket-default/battery-approved.json").read_text())
palette = subprocess.check_output([sys.argv[1], "--palette"], text=True).splitlines()
assert palette == reference["palette"]
pixels = subprocess.check_output([sys.argv[1], "--reference"])
size = reference["width"] * reference["height"]
assert len(pixels) == len(reference["frames"]) * size
for index, frame in enumerate(reference["frames"]):
    data = pixels[index * size:(index + 1) * size]
    assert hashlib.sha256(data).hexdigest() == frame["sha256"], frame
print(f'{len(reference["frames"])} native frames match the approved preview, including charging levels and loop boundaries.')
