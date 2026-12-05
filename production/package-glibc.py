#!/usr/bin/env python3
"""Package the shared glibc runtime (T023, native/GLIBC-RUNTIME.md).

Usage: package-glibc.py QUALIFIED_LIB_DIR LICENSE_DIR OUTPUT.runtime [MKFS_EROFS]
QUALIFIED_LIB_DIR holds the board-qualified Debian glibc closure (the same files minpocket-graphics 1.1.x carried);
LICENSE_DIR holds their notices. MKFS_EROFS defaults to the Buildroot host tool (run inside the production builder;
production/build-glibc.sh does that from the Mac).

The package holds runtime.json, licenses/ and glibc.erofs: a read-only EROFS-LZ4HC image whose root is exactly the
glibc closure plus a `release` file. appctl mounts the installed release's image at /usr/lib/glibc. There is no
uncompressed copy of the libraries anywhere in the package or the store.
"""
import hashlib, json, os, stat, subprocess, sys, tempfile, zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import glibc_runtime as G  # noqa: E402

if len(sys.argv) not in (4, 5):
    raise SystemExit(__doc__)
libs, licenses, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
mkfs = sys.argv[4] if len(sys.argv) == 5 else '/work/output/host/bin/mkfs.erofs'
if out.exists():
    raise SystemExit('Choose a new output path')
sha = lambda data: hashlib.sha256(data).hexdigest()

files = {}
for name in G.LIBRARIES:
    path = libs / name
    data = path.read_bytes()
    if data[:6] != b'\x7fELF\x02\x01' or path.is_symlink():
        raise SystemExit('Not a regular AArch64 ELF file: ' + name)
    files[name] = data
notices = {name: (licenses / name).read_bytes() for name in G.LICENSES}

manifest = {'format': 1, 'id': G.ID, 'abi': 1, 'release': G.RELEASE, 'requires': {'base': 1}, 'commands': {},
            'libraries': []}
with tempfile.TemporaryDirectory() as temp:
    stage = Path(temp) / 'image'
    stage.mkdir()
    for name, data in files.items():
        (stage / name).write_bytes(data)
        (stage / name).chmod(0o555 if name == G.LOADER else 0o444)
    (stage / 'release').write_text(G.RELEASE + '\n')
    (stage / 'release').chmod(0o444)
    stage.chmod(0o755)
    os.utime(stage, (0, 0))
    image = Path(temp) / G.IMAGE
    subprocess.run([mkfs, *G.MKFS_ARGS, '--quiet', str(image), str(stage)], check=True)
    blob = image.read_bytes()
if len(blob) % 4096 or int.from_bytes(blob[1024:1028], 'little') != 0xE0F5E1E2:
    raise SystemExit('mkfs.erofs did not produce a 4 KiB-block EROFS image')

def entry(archive, name, data, mode, compress):
    info = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
    info.create_system = 3
    info.external_attr = (stat.S_IFREG | mode) << 16
    info.compress_type = zipfile.ZIP_DEFLATED if compress else zipfile.ZIP_STORED
    archive.writestr(info, data, compresslevel=9 if compress else None)

with zipfile.ZipFile(out, 'x') as archive:
    entry(archive, 'runtime.json', (json.dumps(manifest, indent=2) + '\n').encode(), 0o644, True)
    entry(archive, G.IMAGE, blob, 0o444, False)  # already compressed
    for name, data in sorted(notices.items()):
        entry(archive, 'licenses/' + name, data, 0o644, True)

record = {'id': G.ID, 'release': G.RELEASE, 'sha256': sha(out.read_bytes()), 'bytes': out.stat().st_size,
          'image_sha256': sha(blob), 'image_bytes': len(blob), 'mount': G.MOUNT,
          'raw_bytes': sum(len(d) for d in files.values()), 'files': {n: sha(d) for n, d in files.items()},
          'mkfs': [Path(mkfs).name, *G.MKFS_ARGS]}
out.with_suffix('.json').write_text(json.dumps(record, indent=2) + '\n')
print(json.dumps({k: record[k] for k in ('release', 'bytes', 'image_bytes', 'raw_bytes', 'sha256')}))
