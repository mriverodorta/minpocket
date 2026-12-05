#!/usr/bin/env python3
"""Pack the GStreamer build (production/build-gstreamer.sh) into separate shared store runtimes (T099).

Each library lives once, in the runtime that owns it, and is shared by every app that requires it:
  glib       GLib 2.90 (glib, gobject, gmodule, gio, gthread) + PCRE2 8-bit (only GLib uses it); requires ffi
  udev       libudev-zero (libudev API from sysfs, no udev daemon)
  gudev      libgudev (GLib binding of libudev); requires glib, udev
  mpg123     libmpg123 (MP3 decoding, LGPL-2.1)
  faad2      libfaad (AAC decoding, GPL-2.0-or-later)
  gstreamer  GStreamer 1.28 core/base/good/bad libraries, the selected plugins (plugins/, including the mpg123 and faad
             decoders), the plugin scanner and the gst-* tools; requires glib, gudev, mpg123, faad2 (and through them
             udev, ffi)
Not packed again here: libffi (store runtime `ffi`), libjpeg, libpng16 and zlib (OS /usr/lib), musl (OS).
Usage: package-gstreamer.py STAGE_DIR SOURCES_DIR OUTPUT_DIR
"""
from pathlib import Path
import hashlib, io, json, os, re, stat, subprocess, sys, tarfile, zipfile

stage, sources, out = (Path(a) for a in sys.argv[1:4])
lib = stage / 'usr/lib'
out.mkdir(parents=True, exist_ok=True)
GST = '1.28.9'
records = {}


def license_from(archive, member, name):
    with tarfile.open(sources / archive) as t:
        return {f'licenses/{name}': t.extractfile(t.getmember(member)).read()}


def libs(*patterns):
    files = {}
    for pattern in patterns:
        matched = [p for p in lib.glob(pattern) if p.is_file() or p.is_symlink()]
        if not matched:
            raise SystemExit(f'No files for {pattern}')
        for p in matched:
            files['lib/' + p.name] = p
    return files


def pack(identity, release, requires, commands, files):
    manifest = {'format': 1, 'id': identity, 'abi': 1, 'release': release, 'requires': dict(base=1, **requires),
                'commands': commands,
                'libraries': sorted(n for n in files if n.startswith('lib/') and '.so' in n)}
    archive = out / (identity + '.runtime')
    items = dict(files)
    items['runtime.json'] = (json.dumps(manifest, sort_keys=True, indent=2) + '\n').encode()
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name, value in sorted(items.items()):
            info = zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0))
            info.create_system = 3
            info.compress_type = zipfile.ZIP_DEFLATED
            if isinstance(value, Path):
                if value.is_symlink():
                    target = os.readlink(value)
                    if '/' in target or str(Path(name).parent / target) not in items:
                        raise SystemExit('Unpacked symlink target: ' + name)
                    data, mode = target.encode(), stat.S_IFLNK | 0o777
                else:
                    data = value.read_bytes()
                    mode = stat.S_IFREG | (0o755 if value.stat().st_mode & 0o111 else 0o644)
            else:
                data, mode = value, stat.S_IFREG | 0o644
            info.external_attr = mode << 16
            z.writestr(info, data)
    os.chmod(archive, 0o600)
    records[identity] = {'release': release, 'archive_bytes': archive.stat().st_size,
                         'sha256': hashlib.sha256(archive.read_bytes()).hexdigest(), 'requires': manifest['requires'],
                         'files': len(files)}
    return files


glib = libs('libglib-2.0.so*', 'libgobject-2.0.so*', 'libgmodule-2.0.so*', 'libgio-2.0.so*', 'libgthread-2.0.so*',
            'libpcre2-8.so*')
glib |= license_from('glib-2.90.2.tar.xz', 'glib-2.90.2/COPYING', 'GLib-LGPL-2.1.txt')
glib |= license_from('pcre2-10.49.tar.bz2', 'pcre2-10.49/LICENCE.md', 'PCRE2.md')
pack('glib', '2.90.2-r1', {'ffi': 1}, {}, glib)

udev = libs('libudev.so*')
udev |= license_from('libudev-zero-1.0.5.tar.gz', 'libudev-zero-1.0.5/LICENSE', 'libudev-zero-ISC.txt')
pack('udev', 'zero-1.0.5-r1', {}, {}, udev)

gudev = libs('libgudev-1.0.so*')
gudev |= license_from('libgudev-238.tar.xz', 'libgudev-238/COPYING', 'libgudev-LGPL-2.1.txt')
pack('gudev', '238-r1', {'glib': 1, 'udev': 1}, {}, gudev)

mpg123 = libs('libmpg123.so*')
mpg123 |= license_from('mpg123-1.32.10.tar.bz2', 'mpg123-1.32.10/COPYING', 'mpg123-LGPL-2.1.txt')
pack('mpg123', '1.32.10-r1', {}, {}, mpg123)

faad2 = libs('libfaad.so*')
faad2 |= license_from('faad2-2.11.2.tar.gz', 'faad2-2.11.2/COPYING', 'faad2-GPL-2.0.txt')
pack('faad2', '2.11.2-r1', {}, {}, faad2)

gst = libs('libgst*-1.0.so*')
for p in sorted((lib / 'gstreamer-1.0').glob('*.so')):
    gst['plugins/' + p.name] = p
gst['libexec/gst-plugin-scanner'] = stage / 'usr/libexec/gstreamer-1.0/gst-plugin-scanner'
gst['libexec/minpocket-video-frames'] = stage / 'usr/libexec/gstreamer-1.0/minpocket-video-frames'  # media SDK helper
tools = ['gst-launch-1.0', 'gst-inspect-1.0', 'gst-play-1.0', 'gst-discoverer-1.0', 'gst-device-monitor-1.0',
         'gst-typefind-1.0']
for t in tools:
    gst['bin/' + t] = stage / 'usr/bin' / t
gst |= license_from(f'gstreamer-{GST}.tar.xz', f'gstreamer-{GST}/COPYING', 'GStreamer-LGPL-2.1.txt')
pack('gstreamer', f'{GST}-r7', {'glib': 1, 'gudev': 1, 'mpg123': 1, 'faad2': 1}, {t: 'bin/' + t for t in tools}, gst)

# ELF audit: every NEEDED library must come from musl, the OS /usr/lib, the existing ffi runtime, or a runtime this
# runtime requires (directly or transitively). A miss means a library would have to be bundled a second time.
os_libs = {'libc.so', 'libz.so.1', 'libjpeg.so.8', 'libpng16.so.16'}
store = {'ffi': {'libffi.so.8'}}
provides = {k: {Path(n).name for n in v if n.startswith('lib/')} for k, v in
            {'glib': glib, 'udev': udev, 'gudev': gudev, 'mpg123': mpg123, 'faad2': faad2, 'gstreamer': gst}.items()}
provides.update(store)
closure = {'glib': ['glib', 'ffi'], 'udev': ['udev'], 'gudev': ['gudev', 'glib', 'ffi', 'udev'],
           'mpg123': ['mpg123'], 'faad2': ['faad2'],
           'gstreamer': ['gstreamer', 'glib', 'ffi', 'gudev', 'udev', 'mpg123', 'faad2']}
readelf = os.environ.get('READELF', 'readelf')
for identity, files in [('glib', glib), ('udev', udev), ('gudev', gudev), ('mpg123', mpg123), ('faad2', faad2),
                         ('gstreamer', gst)]:
    allowed = set(os_libs).union(*(provides[c] for c in closure[identity]))
    for name, path in files.items():
        if not isinstance(path, Path) or path.is_symlink() or path.read_bytes()[:4] != b'\x7fELF':
            continue
        headers = subprocess.check_output([readelf, '-d', str(path)], text=True)
        for need in re.findall(r'\(NEEDED\).*?\[([^\]]+)\]', headers):
            if need not in allowed:
                raise SystemExit(f'{identity}: {name} needs {need}, which no declared runtime provides')
(out / 'runtimes.json').write_text(json.dumps(records, indent=2) + '\n')
print(json.dumps(records, indent=1))
