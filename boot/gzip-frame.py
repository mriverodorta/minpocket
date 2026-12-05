"""Pack a deterministic gzip kernel and verify its exact decoded contents."""
import gzip
import hashlib
import json
from pathlib import Path

raw = Path("Image").read_bytes()
encoded = gzip.compress(raw, compresslevel=9, mtime=0)
if gzip.decompress(encoded) != raw:
    raise SystemExit("Kernel gzip decode verification failed")
Path("Image.gz").write_bytes(encoded)
Path("Image.gz.json").write_text(json.dumps({
    "compression": "gzip", "level": 9, "raw_bytes": len(raw),
    "compressed_bytes": len(encoded),
    "raw_sha256": hashlib.sha256(raw).hexdigest(),
    "compressed_sha256": hashlib.sha256(encoded).hexdigest(),
}, indent=2) + "\n")
