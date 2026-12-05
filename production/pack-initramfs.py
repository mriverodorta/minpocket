"""Pack Buildroot's boot archive as Zstandard and verify its exact decoded bytes."""
import ctypes as C
import gzip
import hashlib
import json
from pathlib import Path
import sys

source, target = map(Path, sys.argv[1:3])
maximum = 128 * 1024 * 1024
with gzip.open(source, "rb") as stream:
    raw = stream.read(maximum + 1)
if not raw.startswith(b"070701") or len(raw) > maximum:
    raise SystemExit("Expected a newc initramfs within 128 MiB")

library = C.CDLL("libzstd.so.1")
library.ZSTD_compressBound.argtypes = [C.c_size_t]
library.ZSTD_compressBound.restype = C.c_size_t
library.ZSTD_compress.argtypes = [C.c_void_p, C.c_size_t, C.c_void_p, C.c_size_t, C.c_int]
library.ZSTD_compress.restype = C.c_size_t
library.ZSTD_decompress.argtypes = [C.c_void_p, C.c_size_t, C.c_void_p, C.c_size_t]
library.ZSTD_decompress.restype = C.c_size_t
library.ZSTD_isError.argtypes = [C.c_size_t]
library.ZSTD_isError.restype = C.c_uint
output = C.create_string_buffer(library.ZSTD_compressBound(len(raw)))
size = library.ZSTD_compress(output, len(output), raw, len(raw), 19)
if library.ZSTD_isError(size):
    raise SystemExit("Initramfs Zstandard compression failed")
data = output.raw[:size]
check = C.create_string_buffer(len(raw))
decoded = library.ZSTD_decompress(check, len(check), data, len(data))
if library.ZSTD_isError(decoded) or decoded != len(raw) or check.raw != raw:
    raise SystemExit("Initramfs exact decode verification failed")
target.write_bytes(data)
record = {"compression": "zstd", "level": 19, "raw_bytes": len(raw),
          "gzip_bytes": source.stat().st_size, "compressed_bytes": len(data),
          "decoded_sha256": hashlib.sha256(raw).hexdigest()}
target.with_suffix(target.suffix + ".json").write_text(json.dumps(record, indent=2) + "\n")
print(json.dumps(record))
