"""The shared glibc runtime (T023): one definition used by every packer and check.

MinPocket's own programs use musl. ARM's GLES driver (libmali) and a few vendor/dev tools need glibc, so the OS
ships one Debian glibc closure as the store runtime `glibc`:
  - installed once, as a compressed read-only EROFS image `glibc.erofs` inside the runtime's store directory
    (no uncompressed copy, not in the cache slots, not inside minpocket-graphics, RetroArch or the USB tools);
  - mounted by `appctl mount` at MOUNT (an empty directory in the /usr system image) before the platform reports
    ready, so every glibc consumer runs `MOUNT/ld-linux-aarch64.so.1 --library-path <own dirs>:MOUNT PROGRAM`.
See native/GLIBC-RUNTIME.md.
"""

ID = 'glibc'
# Debian bookworm glibc 2.36-9+deb12u14 with GCC 12 libstdc++/libgcc_s (the board-qualified Mali closure).
# appctl release tokens allow [a-z0-9._-] only, so the Debian "+" is spelled "-".
RELEASE = '2.36-deb12u14-r1'
MOUNT = '/usr/lib/glibc'
IMAGE = 'glibc.erofs'
LOADER = 'ld-linux-aarch64.so.1'
# The glibc ABI closure that libmali, the compositor, RetroArch and the USB tools share.
LIBRARIES = (LOADER, 'libc.so.6', 'libm.so.6', 'libdl.so.2', 'libpthread.so.0', 'libstdc++.so.6', 'libgcc_s.so.1')
# Notices that travel with these files (Debian package names).
LICENSES = ('libc6.txt', 'libgcc-s1.txt', 'libstdc++6.txt')
# Same compression as the cache slots: LZ4HC level 12 in 64 KiB physical clusters (few, larger SD reads on
# demand paging), root-owned, fixed times and UUID so the image is reproducible.
MKFS_ARGS = ('-zlz4hc,12', '-C65536', '--all-root', '-T0', '-U', '6d696e70-6f63-6b65-676c-696263000001')
