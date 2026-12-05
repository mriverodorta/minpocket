"""Pack a deterministic Zstandard kernel and verify its exact decoded contents.

Level 19, single frame with the content size recorded and no frame checksum:
the FIT SHA-256 hash already authenticates the compressed kernel before
U-Boot decompresses it.
"""
import hashlib
import json
import os
import subprocess
from pathlib import Path

level = int(os.environ.get("MP1_ZSTD_LEVEL", "19"))
if not 1 <= level <= 19:
    raise SystemExit("MP1_ZSTD_LEVEL must be 1..19")
raw = Path("Image").read_bytes()
encoded = subprocess.run(["zstd", "-q", f"-{level}", "--no-check", "--content-size", "-c", "Image"],
                         check=True, capture_output=True).stdout
decoded = subprocess.run(["zstd", "-q", "-d", "-c"], input=encoded, check=True, capture_output=True).stdout
if decoded != raw:
    raise SystemExit("Kernel zstd decode verification failed")
Path("Image.zst").write_bytes(encoded)
version = subprocess.run(["zstd", "--version"], check=True, capture_output=True, text=True).stdout.strip()
Path("Image.zst.json").write_text(json.dumps({
    "compression": "zstd", "level": level, "checksum": False, "tool": version,
    "raw_bytes": len(raw), "compressed_bytes": len(encoded),
    "raw_sha256": hashlib.sha256(raw).hexdigest(),
    "compressed_sha256": hashlib.sha256(encoded).hexdigest(),
}, indent=2) + "\n")
