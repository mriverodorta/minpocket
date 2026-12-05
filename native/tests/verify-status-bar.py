#!/usr/bin/env python3
"""Compare the native component with frozen pre-refactor header pixels."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parents[2]
reference = json.loads((root / "design/themes/minpocket-default/status-bar-reference.json").read_text())
data = subprocess.run([sys.argv[1], "--golden"], check=True, stdout=subprocess.PIPE).stdout
size = reference["bytes_per_frame"]
assert len(data) == reference["frame_count"] * size, "Unexpected reference stream size"
matched = hidden = 0
background = bytes.fromhex("111d22ff")
for index, expected in enumerate(reference["rgba_sha256"]):
    frame = data[index * size:(index + 1) * size]
    if index < 70:
        # The owner replaced the old unknown-battery placeholder with a hidden
        # group. Keep the old reference frozen and explicitly check that change.
        for y in range(28):
            for x in range(155):
                wifi = 124 <= x < 155 and 4 <= y < 24
                if not wifi or index // 5 % 7 == 0:
                    assert frame[(y * 155 + x) * 4:(y * 155 + x + 1) * 4] == background, \
                        f"Unknown battery placeholder is visible in case {index}"
        hidden += 1
        continue
    actual = hashlib.sha256(data[index * size:(index + 1) * size]).hexdigest()
    assert actual == expected, f"Status-bar pixels differ in frozen case {index}"
    matched += 1
print(f"{matched} established frames match the frozen renderer; {hidden} unavailable-battery frames contain no placeholder.")
