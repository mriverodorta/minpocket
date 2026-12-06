#!/usr/bin/env python3
"""Build the MinPocket /usr system image and the first-frame boot archive from the Buildroot target.

Boot archive (FIT CPIO): only the first-frame closure (/init, /sbin/minpocket-*, /lib with the musl loader and
the libraries those programs need, the exFAT tools for Data setup). /usr is an empty mount point.

/usr (system.erofs): read-only EROFS-LZ4HC image of the late system, written to the `system_a` partition (layout
v3, at most 128 MiB) and mounted at /usr (native/system-image.c). Nothing is copied into RAM. Production images that
fit 8 MiB can still go into the v1/v2 window at the end of the `minpocket` partition (install-system-image.py).
  sbin/appctl sbin/e2fsck bin/mkfs.erofs bin/busybox (+applets) libexec/minpocket-{library,app-exec,applog}
  lib/       one copy of each shared library (tools, SDK, UI, Scraper) and lib/os-release
  lib/glibc  empty mount point of the shared glibc runtime (native/GLIBC-RUNTIME.md)
  share/minpocket{,-themes}, share/ca-certificates, share/minpocket/runtimes (OS-provided runtimes),
  share/minpocket/system-apps (system.json + system packages)
  sbin/dropbear (+ bin/dropbearkey), sbin/adbd, libexec/minpocket-usb/{usb-debug,usb-ready,usb-cable},
  lib/minpocket-usb (the USB tools' own libcrypto and libz; glibc is the shared runtime), from MP1_USB_BUNDLE
The image holds no credential of any kind: SSH and adb start only with root-owned developer keys in
/media/Data/.ssh (native/services.c). The build fails if a key file name appears in /usr.
Usage: pack-system-image.py OUT   (OUT/rootfs.cpio.gz is replaced by the boot archive)
"""
from pathlib import Path
import gzip, hashlib, json, os, shutil, subprocess, sys, tempfile
from boot_permissions import normalize_runtime_ancestors
import elf_closure
import glibc_runtime

LIMIT = 128 * 1024 * 1024  # layout v3 system_a
MKFS = '/work/output/host/bin/mkfs.erofs'
UUID = '6d696e70-6f63-6b65-7475-737200000001'  # fixed: reproducible image
APPLETS = ('sh env test [ printf echo pwd true false cat head tail wc cut tr sort uniq grep sed awk find xargs ls '
           'stat readlink realpath basename dirname mkdir rmdir cp mv rm ln chmod touch mktemp date sleep timeout '
           'kill ps id uname du df sha256sum tar gzip gunzip '
           'ip udhcpc route rfkill mkfifo hexdump dmesg mount sync dd arping seq chroot flock').split()
# Runtimes the OS provides from /usr (registry root "/usr"; native/apps/platform/appctl.c os_runtimes()).
# The release is the API level compared with app `runtime_minimums`; ABI changes take a new soname major.
OS_RUNTIMES = {
    'minpocket-sdk': ('1.14.0-r2', {}, {}, ['lib/libminpocket.so.1']),  # 1.14.0: damage-aware presents (T124); r2 faults the second surface buffer in after the first present
    'minpocket-ui': ('1.29.0-r1', {'minpocket-sdk': 1}, {}, ['lib/libminpocket-ui.so.1']),  # 1.29.0: charging screen mp_ui_charging_screen_draw (T131); 1.28.0: gallery (T107); r2 viewer strips alpha 232; r3 fit_rows scrolling list (T097); r4 sliders fill from their minimum (T129)
    'minpocket-style': ('1.0.0-r1', {}, {}, []),
    'minpocket-themes': ('1.3.4-r1', {}, {}, []),  # 1.3.4: Home R2 preview legend binds home.video.hint.opacity + home.video.action (T127); needs UI 1.28.0-r3
    'shell': ('busybox-1.37.0-r1', {}, {a: 'bin/' + a for a in APPLETS}, []),
    'zlib': ('1.3.2-r1', {}, {}, ['lib/libz.so.1']),
}

ADB_KEYS_BUILT, ADB_KEYS = b'/etc/mp1-dev/adb_keys', b'/etc/adb_keys'
CREDENTIAL_NAMES = {'authorized_keys', 'adb_keys', 'ssh-host-key', 'wifi.conf', 'wpa.conf', 'hostkey', 'id_ed25519',
                    'id_rsa', 'adbkey'}


def add_usb_tools(stage):
    """USB debugging tools (adb). They run only when minpocket-services finds root-owned adb keys on Data."""
    bundle = Path(os.environ['MP1_USB_BUNDLE'])
    tools = stage / 'libexec/minpocket-usb'
    tools.mkdir(parents=True)
    for name in ('usb-ready', 'usb-cable'):
        shutil.copyfile(bundle / 'bin' / name, tools / name)
        (tools / name).chmod(0o755)
    shutil.copyfile(here / 'usb/usb-debug', tools / 'usb-debug')
    (tools / 'usb-debug').chmod(0o755)
    # The daemon reads its keys from a compiled-in path (production/dev/adb/auth-client.c). The 2026-11-28 bundle
    # predates /etc/adb_keys: point it there (same length, NUL padded).
    adbd = (bundle / 'bin/adbd').read_bytes()
    if adbd.count(ADB_KEYS_BUILT + b'\0') == 1:
        adbd = adbd.replace(ADB_KEYS_BUILT + b'\0', ADB_KEYS.ljust(len(ADB_KEYS_BUILT) + 1, b'\0'))
    if adbd.count(b'\0' + ADB_KEYS + b'\0') != 1 or ADB_KEYS_BUILT in adbd:
        raise SystemExit('adbd key path is not /etc/adb_keys')
    (stage / 'sbin/adbd').write_bytes(adbd)
    (stage / 'sbin/adbd').chmod(0o755)
    # Their own libraries only; glibc is the shared runtime at /usr/lib/glibc (native/GLIBC-RUNTIME.md).
    libs = stage / 'lib/minpocket-usb'
    libs.mkdir()
    for library in sorted((bundle / 'lib').iterdir()):
        if library.name not in glibc_runtime.LIBRARIES:
            shutil.copyfile(library, libs / library.name)
    if sorted(p.name for p in libs.iterdir()) != ['libcrypto.so.3', 'libz.so.1']:
        raise SystemExit('Unexpected USB tool libraries: ' + ', '.join(p.name for p in libs.iterdir()))
    shutil.copytree(bundle / 'licenses', stage / 'share/minpocket/licenses/usb-debugging')
    # Resolve every tool with the bundle's glibc (same Debian release as the shared runtime) and check that the
    # patched daemon refuses to start here (no /etc/adb_keys in the builder, or no FunctionFS).
    loader = [str(bundle / 'lib/ld-linux-aarch64.so.1'), '--library-path', f'{bundle / "lib"}:{libs}']
    for tool in (tools / 'usb-ready', tools / 'usb-cable', stage / 'sbin/adbd'):
        listed = subprocess.run(loader + ['--list', str(tool)], capture_output=True, text=True, check=True).stdout
        if 'not found' in listed:
            raise SystemExit(f'{tool.name}: {listed}')
    check = subprocess.run(loader + [str(stage / 'sbin/adbd')], capture_output=True, text=True)
    refusals = ('adbd: no trusted development keys', 'adbd: FunctionFS unavailable')
    if check.returncode == 0 or not any(r in check.stdout + check.stderr for r in refusals):
        raise SystemExit('Unexpected USB daemon policy check: ' + check.stdout + check.stderr)


out = Path(sys.argv[1]).resolve()
here = Path(__file__).resolve().parent
with tempfile.TemporaryDirectory() as temp:
    root = Path(temp) / 'root'
    stage = Path(temp) / 'usr'
    root.mkdir()
    with gzip.open(out / 'rootfs.cpio.gz', 'rb') as stream:
        subprocess.run(['cpio', '--quiet', '-id', '--no-absolute-filenames'], input=stream.read(), cwd=root, check=True)

    def closure(programs):
        return elf_closure.closure(root, programs)

    def find_library(name):
        for directory in ('lib', 'usr/lib'):
            if (root / directory / name).exists():
                return f'{directory}/{name}'
        raise SystemExit('Missing on-demand library: ' + name)

    def find(tool):
        for directory in ('sbin', 'usr/sbin', 'bin', 'usr/bin'):
            if (root / directory / tool).is_file():
                return f'{directory}/{tool}'
        raise SystemExit('Missing system tool: ' + tool)

    # Optional store runtime packs (Python, Lua, compiler runtime) and the system app packages.
    subprocess.run(['python3', str(here / 'pack-runtimes.py'), str(root), str(out / 'runtimes'), '/work/output/build'], check=True)
    subprocess.run(['python3', str(here / 'pack-system-apps.py'), str(root), str(out / 'system-apps')], check=True)

    # First-frame boot closure, and the subset that stays resident (its libraries never go into /usr).
    minpocket = sorted(str(p.relative_to(root)) for p in (root / 'sbin').glob('minpocket-*') if p.name != 'minpocket-library')
    boot = closure(minpocket + [n for n in ('usr/sbin/mkfs.exfat', 'usr/sbin/fsck.exfat') if (root / n).exists()])
    # Libraries the boot archive keeps stay out of /usr (musl searches /lib first): one copy each, in every build.
    # libblkid/libuuid/libfdisk serve minpocket-data before /usr mounts; e2fsck in /usr uses the same /lib copies.
    resident = boot

    # /usr programs, then one copy of every library they or the system apps need.
    programs = {'sbin/appctl': 'opt/minpocket-apps/appctl', 'libexec/minpocket-library': 'sbin/minpocket-library',
                'libexec/minpocket-app-exec': 'usr/libexec/minpocket-app-exec', 'libexec/minpocket-applog': 'usr/libexec/minpocket-applog',
                'sbin/e2fsck': find('e2fsck'), 'bin/mkfs.erofs': find('mkfs.erofs'), 'bin/busybox': 'bin/busybox',
                # Network tools (owner decision 2026-12-02): Wi-Fi, iw and the SSH server, started on demand.
                'sbin/wpa_supplicant': find('wpa_supplicant'), 'sbin/wpa_cli': find('wpa_cli'),
                'sbin/iw': find('iw'), 'sbin/dropbear': find('dropbear')}
    apps = ['opt/minpocket-apps/scraper-app', 'opt/minpocket-apps/scraper-worker']
    # Loaded with dlopen by appctl/minpocket-app-exec (apps/platform/platform-libs.h), so not DT_NEEDED; UI 2 by the
    # launcher's system overlay (native/system-overlay.c, T124 phase 4) after the second refresh, once /usr is mounted.
    on_demand = [find_library(n) for n in ('libarchive.so.13', 'libmbedcrypto.so.16', 'libminpocket-ui.so.2')]
    needed = closure(list(programs.values()) + apps + on_demand)
    for target, source in programs.items():
        (stage / target).parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile((root / source).resolve(), stage / target)
        (stage / target).chmod(0o755)
    for applet in APPLETS:
        (stage / 'bin' / applet).symlink_to('busybox')
    libraries = {}
    for name in sorted(needed):
        if not name.startswith(('lib/', 'usr/lib/')) or name == elf_closure.INTERPRETER or name in resident:
            continue
        source, base = root / name, Path(name).name
        if base in libraries:
            raise SystemExit('Conflicting library names: ' + base)
        libraries[base] = name
        target = stage / 'lib' / base
        target.parent.mkdir(parents=True, exist_ok=True)
        if source.is_symlink():
            target.symlink_to(source.resolve().name)
        else:
            shutil.copyfile(source, target)
            target.chmod(0o755)
    for base in libraries:
        if not (stage / 'lib' / base).exists():
            raise SystemExit('Library alias without its file: ' + base)
    for required in ('libminpocket.so.1', 'libminpocket-ui.so.1', 'libminpocket-ui.so.2', 'libz.so.1'):
        if required not in libraries:
            raise SystemExit('System image lacks ' + required)
    shutil.copyfile(root / 'usr/lib/os-release', stage / 'lib/os-release')
    # Mount point of the shared glibc runtime (T023, native/GLIBC-RUNTIME.md): appctl mounts the installed `glibc`
    # store runtime's compressed image here. Its 2.3 MB image does not fit the 8 MiB window, and no glibc
    # program runs before the app store is mounted, so the window holds only the empty directory.
    (stage / glibc_runtime.MOUNT[len('/usr/'):]).mkdir()
    # glibc-only sonames (musl builds may legitimately ship their own libgcc_s/libstdc++ in /usr/lib).
    if set(libraries) & {'ld-linux-aarch64.so.1', 'libc.so.6', 'libm.so.6', 'libdl.so.2', 'libpthread.so.0'}:
        raise SystemExit('glibc belongs to the glibc runtime, not the system image')
    # Network service scripts (production/network) and the Wi-Fi firmware the kernel loads from /usr/lib/firmware.
    network = stage / 'libexec/minpocket-network'
    network.mkdir(parents=True)
    for script in sorted((here / 'network').iterdir()):
        shutil.copyfile(script, network / script.name)
        (network / script.name).chmod(0o755)
    firmware = stage / 'lib/firmware'
    shutil.copytree(here / 'firmware', firmware)
    for name in ('regulatory.db', 'regulatory.db.p7s'):
        shutil.copyfile(root / 'lib/firmware' / name, firmware / name)

    # Shared data.
    share = stage / 'share'
    shutil.copytree(root / 'usr/share/minpocket', share / 'minpocket', symlinks=True)
    shutil.copytree(root / 'usr/share/minpocket-themes', share / 'minpocket-themes', symlinks=True)
    (share / 'ca-certificates').mkdir()
    shutil.copyfile((root / 'etc/ssl/certs/ca-certificates.crt').resolve(), share / 'ca-certificates/ca-certificates.crt')
    (share / 'minpocket/python').mkdir()
    shutil.copyfile(root / 'opt/minpocket-sdk/python/minpocket.py', share / 'minpocket/python/minpocket.py')
    shutil.copyfile(root / 'opt/minpocket-apps/busybox.LICENSE', share / 'minpocket/licenses/BusyBox.txt')
    shutil.copytree(out / 'system-apps', share / 'minpocket/system-apps')
    (share / 'minpocket/runtimes').mkdir()
    for identity, (release, requires, commands, libs) in OS_RUNTIMES.items():
        for name in libs + list(commands.values()):
            if not (stage / name).exists():
                raise SystemExit(f'OS runtime {identity} names a missing file: {name}')
        descriptor = {'format': 1, 'id': identity, 'abi': 1, 'release': release, 'requires': dict(base=1, **requires),
                      'commands': commands, 'libraries': libs}
        (share / f'minpocket/runtimes/{identity}.json').write_text(json.dumps(descriptor, sort_keys=True, indent=2) + '\n')
    add_usb_tools(stage)
    (stage / 'bin/dropbearkey').symlink_to('../sbin/dropbear')  # multi-call: host key generation
    leaked = sorted(str(p.relative_to(stage)) for p in stage.rglob('*') if p.name in CREDENTIAL_NAMES)
    if leaked:
        raise SystemExit('Credential files in the system image: ' + ', '.join(leaked))
    for path in [stage, *stage.rglob('*')]:
        if path.is_dir() and not path.is_symlink():
            path.chmod(0o755)
        elif path.is_file() and not path.is_symlink() and not path.stat().st_mode & 0o111:
            path.chmod(0o644)

    image = out / 'system.erofs'
    image.unlink(missing_ok=True)
    subprocess.run([MKFS, '-zlz4hc,12', '--all-root', '-T0', '-U', UUID, str(image), str(stage)],
                   check=True, stdout=subprocess.DEVNULL)
    if image.stat().st_size > LIMIT:
        raise SystemExit(f'System image is {image.stat().st_size} bytes; system_a holds {LIMIT}')

    # Boot archive: move the boot closure out of /usr (it must not be shadowed by the /usr mount).
    for name in sorted(boot):
        if not name.startswith('usr/'):
            continue
        source, target = root / name, root / name[4:]
        target.parent.mkdir(parents=True, exist_ok=True)
        if target.exists() or target.is_symlink():
            raise SystemExit('Boot path conflict: ' + name)
        if source.is_symlink() and os.readlink(source).startswith('/'):
            target.symlink_to(source.resolve().name)
            source.unlink()
        else:
            os.rename(source, target)
    kept = {n[4:] if n.startswith('usr/') else n for n in boot}
    removed = []
    for directory in ('bin', 'sbin', 'lib'):
        for path in sorted((root / directory).iterdir()):
            name = str(path.relative_to(root))
            if name not in kept and (path.is_file() or path.is_symlink()):
                path.unlink()
                removed.append(name)
    for name in ('usr', 'opt', 'var/www', 'etc/network', 'etc/ssl', 'etc/mke2fs.conf', 'linuxrc',
                 'etc/init.d/S50dropbear', 'etc/default/dropbear', 'etc/dropbear', 'lib/firmware'):
        path = root / name
        if path.is_dir() and not path.is_symlink():
            shutil.rmtree(path)
        elif path.exists() or path.is_symlink():
            path.unlink()
        removed.append(name)
    (root / 'usr').mkdir(mode=0o755)
    (root / 'bin/sh').symlink_to('/usr/bin/busybox')
    # The only login shell (dropbear rejects accounts whose shell is not listed; Buildroot lists /bin/ash, /bin/hush).
    (root / 'etc/shells').write_text('/bin/sh\n')
    (root / 'etc/ssl/certs').mkdir(parents=True)
    (root / 'etc/ssl/certs/ca-certificates.crt').symlink_to('/usr/share/ca-certificates/ca-certificates.crt')
    resolver = root / 'etc/resolv.conf'  # published by the network service (production/network/publish-resolver)
    if resolver.exists() or resolver.is_symlink():
        resolver.unlink()
    resolver.symlink_to('/run/resolv.conf')
    release = root / 'etc/os-release'
    if release.exists() or release.is_symlink():
        release.unlink()
    release.symlink_to('../usr/lib/os-release')
    if not closure(minpocket) <= kept:
        raise SystemExit('Boot programs need files outside the boot archive')
    names = ['.'] + sorted(str(p.relative_to(root)) for p in root.rglob('*'))
    raw = subprocess.run(['cpio', '--quiet', '--null', '-o', '--format=newc', '--owner=0:0', '--reproducible'],
                         cwd=root, input=('\0'.join(names) + '\0').encode(), stdout=subprocess.PIPE, check=True).stdout
    raw, ancestor_permissions = normalize_runtime_ancestors(raw)
    (out / 'rootfs.cpio.gz').write_bytes(gzip.compress(raw, compresslevel=9, mtime=0))
    data = image.read_bytes()
    record = {'system_image_bytes': len(data), 'limit_bytes': LIMIT, 'sha256': hashlib.sha256(data).hexdigest(),
              'libraries': sorted(libraries), 'programs': sorted(programs), 'os_runtimes': sorted(OS_RUNTIMES),
              'removed_from_boot': removed, 'protected_ancestor_permissions': ancestor_permissions}
    (out / 'system-image.json').write_text(json.dumps(record, indent=2) + '\n')
    print(json.dumps({k: record[k] for k in ('system_image_bytes', 'sha256')}))
