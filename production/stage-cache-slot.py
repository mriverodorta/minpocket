#!/usr/bin/env python3
"""Stage a cache slot tree (todo 1.6) from the shared graphics runtime package.

Layout:
  /slot.json                      {"format":1,"graphics":"<release>","check_crc32":N}
  /check.bin                      64 KiB of fixed incompressible bytes: they live in compressed data
                                  blocks (slot.json is small enough to be stored inline), so the
                                  device can detect a slot whose header survived but data did not
  /graphics/<release>/bin/        minpocket-gpu-compositor (0555)
  /graphics/<release>/lib/        libmali.so.1 and libdrm.so.2 (0444)
glibc is not staged: it is the shared `glibc` runtime, one compressed image mounted at /usr/lib/glibc (T023,
native/GLIBC-RUNTIME.md). A graphics release that still carries a glibc closure (before 1.2.0-r1) is refused.
Usage: stage-cache-slot.py GRAPHICS_RUNTIME STAGE_DIRECTORY
"""
import hashlib
import json
import sys
import zipfile
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import glibc_runtime  # noqa: E402

package, stage = Path(sys.argv[1]), Path(sys.argv[2])
with zipfile.ZipFile(package) as archive:
    runtime = json.loads(archive.read('runtime.json'))
    release = runtime.get('release') or runtime.get('version')
    if runtime.get('id') != 'minpocket-graphics' or not release or '/' in release:
        raise SystemExit('Not a minpocket-graphics runtime package')
    base = stage / 'graphics' / release
    for info in archive.infolist():
        name = info.filename
        if info.is_dir() or not name.startswith(('bin/', 'lib/')):
            continue
        if '..' in Path(name).parts:
            raise SystemExit('Unsafe path in runtime package')
        if Path(name).name in glibc_runtime.LIBRARIES:
            raise SystemExit('Graphics runtime carries glibc; use minpocket-graphics 1.2.0-r1 or later')
        target = base / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(archive.read(info))
        target.chmod(0o555 if name.startswith('bin/') else 0o444)
    if not (base / 'lib/libmali.so.1').is_file():
        raise SystemExit('Runtime package has no lib/libmali.so.1')
for directory in [stage, *stage.rglob('*')]:
    if directory.is_dir():
        directory.chmod(0o755)
check = hashlib.shake_256(b'minpocket-cache-slot-check').digest(65536)
(stage / 'check.bin').write_bytes(check)
(stage / 'check.bin').chmod(0o444)
(stage / 'slot.json').write_text(json.dumps({'format': 1, 'graphics': release, 'check_crc32': zlib.crc32(check)}) + '\n')
(stage / 'slot.json').chmod(0o444)
