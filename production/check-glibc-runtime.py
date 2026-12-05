#!/usr/bin/env python3
"""Host check for the shared glibc runtime (T023, native/GLIBC-RUNTIME.md).

Proves, for a set of build artifacts, that
  1. the glibc closure exists exactly once (inside glibc.runtime's glibc.erofs) and nowhere else: not loose in that
     package, not in minpocket-graphics, not in RetroArch, not in the /usr system image (which must hold the empty
     mount point), not in a cache slot staged from the graphics runtime, not in the dev runtime / USB tools;
  2. every consumer's loader and library path, as its launcher source builds it, resolves every DT_NEEDED entry, with
     the loader and all glibc libraries coming from /usr/lib/glibc.
Optional --before-* inputs are inventoried for the size/duplication report only.

Runs inside the production builder (needs fsck.erofs and debugfs); production/check-glibc-runtime.sh starts it.
Usage: check-glibc-runtime.py --glibc G.runtime --graphics GR.runtime [--retroarch RA.app] [--system-image usr.erofs]
         [--dev-runtime dev-runtime.ext4] [--usb-bundle DIR] [--before-store apps.tar] [--before-slot slot.erofs]
         [--before-dev-runtime ext4] [--report OUT.md]
"""
import argparse, hashlib, io, json, os, re, shutil, struct, subprocess, sys, tarfile, tempfile, zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import glibc_runtime as G  # noqa: E402

NATIVE = HERE.parent / 'native'
FSCK = os.environ.get('FSCK_EROFS', '/work/output/host/bin/fsck.erofs')
GLIBC_ONLY = {'ld-linux-aarch64.so.1', 'libc.so.6', 'libm.so.6', 'libdl.so.2', 'libpthread.so.0'}
failures = []


def check(ok, message):
    print(('ok   ' if ok else 'FAIL ') + message)
    if not ok:
        failures.append(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def elf_info(data):
    """(soname, needed, interpreter) of an ELF64 little-endian object, or None for other files."""
    if data[:6] != b'\x7fELF\x02\x01':
        return None
    phoff, = struct.unpack_from('<Q', data, 0x20)
    phentsize, phnum = struct.unpack_from('<HH', data, 0x36)
    loads, dynamic, interp = [], None, None
    for i in range(phnum):
        p_type, _, p_offset, p_vaddr, _, p_filesz = struct.unpack_from('<IIQQQQ', data, phoff + i * phentsize)
        if p_type == 1:
            loads.append((p_vaddr, p_offset, p_filesz))
        elif p_type == 2:
            dynamic = (p_offset, p_filesz)
        elif p_type == 3:
            interp = data[p_offset:p_offset + p_filesz].rstrip(b'\0').decode()
    if not dynamic:
        return ('', [], interp)
    entries = [struct.unpack_from('<qQ', data, dynamic[0] + i) for i in range(0, dynamic[1], 16)]
    strtab = next((v for t, v in entries if t == 5), None)
    def offset(vaddr):
        for start, off, size in loads:
            if start <= vaddr < start + size:
                return off + vaddr - start
        raise ValueError('address outside PT_LOAD')
    def string(index):
        at = offset(strtab) + index
        return data[at:data.index(b'\0', at)].decode()
    needed = [string(v) for t, v in entries if t == 1]
    soname = next((string(v) for t, v in entries if t == 14), '')
    return (soname, needed, interp)


def erofs_extract(image, target):
    target.mkdir(parents=True)
    subprocess.run([FSCK, '--extract=' + str(target), '--force', '--no-preserve-owner', str(image)], check=True,
                   stdout=subprocess.DEVNULL)
    return target


def zip_extract(archive, target):
    with zipfile.ZipFile(archive) as z:
        for info in z.infolist():
            if info.is_dir() or '..' in Path(info.filename).parts:
                continue
            path = target / info.filename
            path.parent.mkdir(parents=True, exist_ok=True)
            mode = info.external_attr >> 16
            if (mode & 0o170000) == 0o120000:
                path.symlink_to(z.read(info).decode())
            else:
                path.write_bytes(z.read(info))
    return target


def ext4_extract(image, target):
    target.mkdir(parents=True)
    subprocess.run(['debugfs', '-R', 'rdump / ' + str(target), str(image)], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    return target


def tree_files(root):
    for path in sorted(root.rglob('*')):
        if path.is_file() and not path.is_symlink():
            yield path


# Reference closure (the only copy) ---------------------------------------------------------------------------
def classify(name, data, reference):
    """'glibc' for a copy of a reference glibc file or any glibc-only soname; None otherwise."""
    if sha(data) in reference:
        return 'glibc'
    if name in GLIBC_ONLY:
        return 'glibc'
    if name in G.LIBRARIES:
        info = elf_info(data)
        if info and 'libc.so.6' in info[1]:
            return 'glibc'  # a glibc build of libstdc++/libgcc_s (musl builds need libc.so)
    return None


def inventory(label, root, reference, inside=''):
    found = []
    for path in tree_files(root):
        data = path.read_bytes()
        if classify(path.name, data, reference):
            found.append({'artifact': label, 'path': inside + str(path.relative_to(root)), 'bytes': len(data),
                          'sha256': sha(data)})
    return found


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for name in ('glibc', 'graphics'):
        ap.add_argument('--' + name, type=Path, required=True)
    for name in ('retroarch', 'old-graphics', 'system-image', 'dev-runtime', 'usb-bundle', 'before-store', 'before-slot',
                 'before-dev-runtime', 'report'):
        ap.add_argument('--' + name, type=Path)
    a = ap.parse_args()
    work = Path(tempfile.mkdtemp(prefix='glibc-check-'))
    try:
        run(a, work)
    finally:
        shutil.rmtree(work)
    print('\n%d failure(s)' % len(failures))
    return 1 if failures else 0


def run(a, work):
    # 1. The glibc runtime package: runtime.json, licenses and one compressed image; nothing loose.
    with zipfile.ZipFile(a.glibc) as z:
        names = z.namelist()
        manifest = json.loads(z.read('runtime.json'))
        image_bytes = z.read(G.IMAGE)
    check(manifest == {'format': 1, 'id': G.ID, 'abi': 1, 'release': G.RELEASE, 'requires': {'base': 1},
                       'commands': {}, 'libraries': []}, 'glibc runtime.json is %s %s ABI 1' % (G.ID, G.RELEASE))
    check(sorted(names) == sorted(['runtime.json', G.IMAGE] + ['licenses/' + n for n in G.LICENSES]),
          'glibc package holds only runtime.json, %s and the notices' % G.IMAGE)
    (work / 'g.erofs').write_bytes(image_bytes)
    mount = erofs_extract(work / 'g.erofs', work / 'usr/lib/glibc')
    content = sorted(p.name for p in mount.iterdir())
    check(content == sorted(list(G.LIBRARIES) + ['release']), 'image root is exactly the closure + release')
    check((mount / 'release').read_text() == G.RELEASE + '\n', 'image release file matches ' + G.RELEASE)
    check(os.access(mount / G.LOADER, os.X_OK), 'image loader is executable')
    reference = {sha((mount / n).read_bytes()): n for n in G.LIBRARIES}
    raw = sum((mount / n).stat().st_size for n in G.LIBRARIES)

    checked = [a.glibc.name, a.graphics.name, 'cache slot staged from it'] + [
        str(x.name) for x in (a.retroarch, a.system_image, a.dev_runtime, a.usb_bundle) if x]
    after = [{'artifact': a.glibc.name, 'path': G.IMAGE + ' (compressed image, %d files)' % len(G.LIBRARIES),
              'bytes': len(image_bytes), 'sha256': sha(image_bytes)}]
    # Loose copies in the glibc package itself (there must be none outside the image).
    loose = zip_extract(a.glibc, work / 'glibc-pkg')
    (loose / G.IMAGE).unlink()
    after += inventory(a.glibc.name, loose, reference)

    # 2. minpocket-graphics: no glibc, requires glibc.
    graphics = zip_extract(a.graphics, work / 'graphics')
    gmanifest = json.loads((graphics / 'runtime.json').read_text())
    check(gmanifest.get('requires', {}).get(G.ID) == 1, 'minpocket-graphics %s requires glibc' % gmanifest['release'])
    after += inventory(a.graphics.name, graphics, reference)
    # The cache slot is built from the installed graphics runtime: stage it the way the Mac/device builders do.
    slot = work / 'slot'
    staged = subprocess.run([sys.executable, str(HERE / 'stage-cache-slot.py'), str(a.graphics), str(slot)],
                            capture_output=True, text=True)
    check(staged.returncode == 0, 'cache slot stages from this graphics runtime ' + staged.stderr.strip())
    if staged.returncode == 0:
        after += inventory('cache slot (staged from %s)' % a.graphics.name, slot, reference)

    retroarch = None
    if a.retroarch:
        retroarch = zip_extract(a.retroarch, work / 'retroarch')
        after += inventory(a.retroarch.name, retroarch, reference)
    if a.system_image:
        usr = erofs_extract(a.system_image, work / 'usr-image')
        point = usr / 'lib/glibc'
        check(point.is_dir() and not any(point.iterdir()), '/usr image has the empty mount point lib/glibc')
        after += inventory(a.system_image.name, usr, reference, '/usr/')
    if a.dev_runtime:
        after += inventory(a.dev_runtime.name, ext4_extract(a.dev_runtime, work / 'dev'), reference)
    usb = None
    if a.usb_bundle:
        # As production/pack-system-image.py installs them: own libraries in /usr/lib/minpocket-usb, no glibc file.
        usb = work / 'usbroot'
        (usb / 'usr/lib/minpocket-usb').mkdir(parents=True)
        for library in (a.usb_bundle / 'lib').iterdir():
            if library.name not in G.LIBRARIES:
                shutil.copyfile(library, usb / 'usr/lib/minpocket-usb' / library.name)
        shutil.copytree(a.usb_bundle / 'bin', usb / 'usr/libexec/minpocket-usb')
        after += inventory('/usr USB tools (from %s)' % a.usb_bundle.name, usb, reference)

    by_library = {}
    for entry in after[1:]:
        by_library.setdefault(Path(entry['path']).name, []).append(entry)
    check(not by_library, 'one copy: no glibc file outside %s (found %s)' % (G.IMAGE,
          ', '.join('%s: %s' % (e['artifact'], e['path']) for v in by_library.values() for e in v) or 'none'))

    # 3. Loader paths, as the sources build them.
    sources = {
        'service.c': (NATIVE / 'graphics/service.c').read_text(),
        'runtime.h': (NATIVE / 'graphics/runtime.h').read_text(),
        'glibc-runtime.h': (NATIVE / 'glibc-runtime.h').read_text(),
        'appctl.c': (NATIVE / 'apps/platform/appctl.c').read_text(),
        'usb-debug': (HERE / 'usb/usb-debug').read_text(),
        'pack-system-image.py': (HERE / 'pack-system-image.py').read_text(),
    }
    check('#define MP_GLIBC_ROOT "%s"' % G.MOUNT in sources['glibc-runtime.h'], 'glibc-runtime.h mounts at ' + G.MOUNT)
    check(re.search(r'if\(!mp_glibc_mount\(\)\)mp_startup_trace\("glibc_mounted"\);\s*mp_startup_trace\("tmp_begin"\)',
                    sources['appctl.c']) is not None, 'appctl mount mounts glibc before platform ready')
    check('MP_GLIBC_ROOT ":%s:%s",g->driver_dir,g->lib' in sources['service.c'] and 'loader=MP_GLIBC_LOADER' in sources['service.c'],
          'compositor path: <glibc>:<driver dir>:<graphics lib>, loader from <glibc>')
    check('mp_graphics_glibc_dir' not in sources['runtime.h'] + sources['service.c'] and 'ld-linux' not in sources['runtime.h'],
          'compositor has no other glibc source')
    check('registry' not in sources['usb-debug'] and 'minpocket-graphics' not in sources['usb-debug'],
          'USB tools have no other glibc source')
    check('libc\\\\.so\\\\.6' in sources['appctl.c'] and '--exclude-regex=^graphics/[^/]+/lib/(ld-linux' in sources['appctl.c'],
          'on-device cache slot build excludes glibc')
    check('glibc=%s\nlibs=/usr/lib/minpocket-usb\n' % G.MOUNT in sources['usb-debug'] and
          '--library-path "$glibc:$libs"' in sources['usb-debug'], 'USB tools path: <glibc>:/usr/lib/minpocket-usb')
    check('glibc_runtime.MOUNT' in sources['pack-system-image.py'], 'pack-system-image.py creates the mount point')

    roots = {G.MOUNT: mount}
    def resolve(label, objects, path, aliases=None):
        """Every NEEDED entry of objects (transitively) resolves along path; glibc names only in G.MOUNT."""
        missing, wrong, seen = [], [], set()
        todo = list(objects)
        while todo:
            obj = todo.pop()
            info = elf_info(obj.read_bytes())
            for name in (info[1] if info else []):
                if name in seen:
                    continue
                seen.add(name)
                hit = None
                for directory in path:
                    if aliases is not None and directory == '$aliases':
                        if name in aliases:
                            hit = (directory, aliases[name])
                            break
                        continue
                    candidate = roots.get(directory, Path(directory)) / name
                    if candidate.is_file():
                        hit = (directory, candidate)
                        break
                if not hit:
                    missing.append(name)
                    continue
                if name in G.LIBRARIES and hit[0] != G.MOUNT:
                    wrong.append('%s from %s' % (name, hit[0]))
                todo.append(hit[1])
        check(not missing and not wrong, '%s: %d libraries resolve, glibc from %s%s' % (
            label, len(seen), G.MOUNT, '' if not missing and not wrong else ' (missing %s; wrong %s)' % (missing, wrong)))

    driver_dir = slot / 'graphics' / gmanifest['release'] / 'lib'
    roots['<driver dir>'] = driver_dir
    roots['<graphics>/lib'] = graphics / 'lib'
    compositor = graphics / 'bin/minpocket-gpu-compositor'
    check(elf_info(compositor.read_bytes())[2] is not None, 'compositor is a dynamic glibc program')
    resolve('GPU compositor', [compositor], [G.MOUNT, '<driver dir>', '<graphics>/lib'])
    resolve('GPU compositor (driver not ready: installed copy)', [compositor], [G.MOUNT, '<graphics>/lib'])
    if a.old_graphics:
        old = zip_extract(a.old_graphics, work / 'old-graphics')
        roots['<old graphics>/lib'] = old / 'lib'
        resolve('GPU compositor with %s (carries glibc)' % a.old_graphics.name, [old / 'bin/minpocket-gpu-compositor'],
                [G.MOUNT, '<old graphics>/lib'])
    if retroarch:
        launch = (retroarch / 'launch.sh').read_text()
        repo = HERE.parents[1] / 'minpocket-retroarch/package/launch.sh'
        source = repo.read_text() if repo.is_file() else ''
        exec_form = '"$glibc/ld-linux-aarch64.so.1" --library-path "$glibc:$aliases:$graphics:$mali/lib"'
        if exec_form not in launch:
            print('note RetroArch package %s predates the shared glibc launch.sh; checking the repo launch.sh' % a.retroarch.name)
        check(exec_form in source and 'glibc=/usr/lib/glibc' in source and 'glibc=$mp_entry' not in source and
              source.count('--library-path "$glibc:') == 3, 'RetroArch launch.sh path: $glibc:$aliases:$graphics:$mali/lib only')
        mali = retroarch / 'mali'
        roots['$graphics'] = graphics / 'lib'
        roots['$mali/lib'] = mali / 'lib'
        aliases = {n: graphics / 'lib/libmali.so.1' for n in ('libEGL.so.1', 'libGLESv2.so.2', 'libgbm.so.1', 'libmali.so.1')}
        objects = [mali / 'bin/retroarch'] + sorted((mali / 'cores').glob('*.so')) + sorted((mali / 'modules').glob('*.so'))
        objects = [o for o in objects if o.is_file() and not o.is_symlink()]
        resolve('RetroArch (%d objects: frontend, cores, modules)' % len(objects), objects,
                [G.MOUNT, '$aliases', '$graphics', '$mali/lib'], aliases)
        if a.old_graphics:
            roots['$graphics'] = old / 'lib'
            resolve('RetroArch with %s (carries glibc)' % a.old_graphics.name, objects,
                    [G.MOUNT, '$aliases', '$graphics', '$mali/lib'], aliases)
    if usb:
        roots['/usr/lib/minpocket-usb'] = usb / 'usr/lib/minpocket-usb'
        tools = sorted((usb / 'usr/libexec/minpocket-usb').iterdir())
        resolve('USB tools (%s)' % ', '.join(t.name for t in tools), tools, [G.MOUNT, '/usr/lib/minpocket-usb'])

    before = []
    if a.before_store:
        with tarfile.open(a.before_store) as t:
            for member in t.getmembers():
                if member.isfile() and Path(member.name).name in G.LIBRARIES:
                    data = t.extractfile(member).read()
                    if classify(Path(member.name).name, data, reference):
                        before.append({'artifact': 'apps store (' + a.before_store.name + ')', 'path': member.name,
                                       'bytes': len(data), 'sha256': sha(data)})
    if a.before_slot:
        for slot_name in ('cache_a', 'cache_b'):
            before += inventory('%s (image %s)' % (slot_name, a.before_slot.name),
                                erofs_extract(a.before_slot, work / ('before-' + slot_name)), reference)
    if a.before_dev_runtime:
        before += inventory('dev runtime (' + a.before_dev_runtime.name + ')',
                            ext4_extract(a.before_dev_runtime, work / 'before-dev'), reference)

    if a.report:
        lines = ['# glibc copies: before / after (T023)', '',
                 'Generated by `production/check-glibc-runtime.py`. Library set: ' + ', '.join(G.LIBRARIES) +
                 ' (%d bytes uncompressed).' % raw, '', '## Before', '',
                 '| Artifact | Path | Bytes |', '|---|---|---|']
        lines += ['| %s | %s | %d |' % (e['artifact'], e['path'], e['bytes']) for e in before]
        lines += ['', 'Before: %d glibc file paths, %d bytes of file contents (the apps store copy is uncompressed; each'
                  ' cache slot stores its copy LZ4HC-compressed; dev-runtime `opt/minpocket-usb/lib` entries are hard'
                  ' links to its `lib/` copies).' % (len(before), sum(e['bytes'] for e in before)), '', '## After', '',
                  'Checked for copies: ' + ', '.join(checked) + '.', '',
                  '| Artifact | Path | Bytes on card |', '|---|---|---|']
        lines += ['| %s | %s | %d |' % (e['artifact'], e['path'], e['bytes']) for e in after]
        lines += ['', 'After: one copy, %d bytes on the card (%.0f%% of the %d raw bytes).'
                  % (len(image_bytes), 100.0 * len(image_bytes) / raw, raw), '',
                  'Checks: %d failure(s).' % len(failures)]
        a.report.write_text('\n'.join(lines) + '\n')


if __name__ == '__main__':
    sys.exit(main())
