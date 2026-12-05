# Shared glibc runtime (T023)

MinPocket programs use musl. ARM's GLES driver (`libmali.so.1`) is a glibc binary, so everything that loads it
(the GPU compositor, RetroArch) is a glibc process too, and so are the development USB tools. The OS ships **one**
Debian glibc closure that all of them share:

| | |
|---|---|
| Runtime | store runtime `glibc`, ABI 1, release `2.36-deb12u14-r1` (Debian bookworm glibc 2.36-9+deb12u14, GCC 12 libstdc++/libgcc_s) |
| Files | `ld-linux-aarch64.so.1`, `libc.so.6`, `libm.so.6`, `libdl.so.2`, `libpthread.so.0`, `libstdc++.so.6`, `libgcc_s.so.1` (+ `release`) |
| On the card | once: `apps:/runtimes/glibc/1/<release>/glibc.erofs`, a read-only EROFS-LZ4HC image (64 KiB clusters), 2.32 MB for 4.89 MB of libraries |
| Path | **`/usr/lib/glibc`** (loader `/usr/lib/glibc/ld-linux-aarch64.so.1`) |
| Mounted by | `appctl mount` (`native/glibc-runtime.h`), loop device with direct I/O, before the app platform reports ready |
| State | `/run/minpocket-glibc.state`: `ok|failed|absent|invalid-* release=… loop=N direct_io=1 errno=… begin_ms=… mounted_ms=…` |
| Definition | `production/glibc_runtime.py` (names, release, path, mkfs options; used by every packer and check) |

Not in: the `/usr` system image (only the empty mount point), the cache slots, `minpocket-graphics` (≥ 1.2.0-r1),
RetroArch, the dev USB bundle. `production/check-glibc-runtime.py` fails a build that has a second copy.

## Why here, and not in the cache slot or `/usr`

Boot timeline (Linux ms, MP1 I/O-watch boot trace, 2026-12-02):

| Event | ms |
|---|---|
| SD card usable (SDR104 tuning done) | 444 |
| `/usr` EROFS mounted (`dm-0`, `system_image_mounted`) | 453 |
| `apps` store ready (`app_storage_ready`) | 702 |
| platform ready (`platform_mount_return`) | 719 |
| cache slot `cache_b` mounted (boot background) | 727 |
| graphics driver bound from the slot (`driver.log`) | 790–794 |
| RetroArch exec, **first glibc process** (`app_privileges_begin` 968, then `exec ld-linux`) | ~968 |
| GPU compositor (second glibc process) | after the game/Home is up (seconds later; `compositor_start_ms` 4.2–5.8 s in the 2026-11-30 driver runs) |

Nothing that needs glibc runs before `/usr` is mounted: every glibc program is started from the `apps` store (its
loader path came from the graphics runtime there), which is usable only ~250 ms after `/usr`. The "early" cache slot
mounts *after* `/usr` and after the store. So glibc does not need the cache slot. `/usr` would be the natural home, but
the 8 MiB `/usr` window holds 7.07 MB already (build `PldysPPp`) and the glibc image is 2.32 MB.

The store holds the runtime as one compressed image instead of loose files, so it gets the cache slot's benefit
(fewer SD bytes on RetroArch's page faults: ~3.8 MB of uncompressed glibc pages were read from `apps` during each
RetroArch start) without a copy per slot. It is mounted at ~702 ms, before the first consumer at ~968 ms. If the
`/usr` window grows later (eMMC layout), the image can move into `/usr` with the same path.

## Using it (apps and OS components)

A glibc program is started through the shared loader with an explicit library path; never add `/usr/lib/glibc`
to `LD_LIBRARY_PATH` of a musl process (musl would search it).

```sh
exec /usr/lib/glibc/ld-linux-aarch64.so.1 --library-path "$MP_APP_ROOT/lib:/usr/lib/glibc" "$MP_APP_ROOT/bin/tool" "$@"
```

- Manifest: declare `"requires": {"base": 1, "glibc": 1, …}`. This keeps the runtime installed (the store prune keeps
  every required root) and makes the install fail on an OS without it. The path is fixed; the registry record
  `registry/runtime-glibc.json` (root `/var/lib/minpocket/applications/runtimes/glibc/1/<release>`) only says which
  release is mounted.
- Link against Debian bookworm (glibc ≤ 2.36, GCC 12, AArch64). Ship only libraries that are not in the list above,
  in the app's own `lib/`. A binary linked with the default interpreter `/lib/ld-linux-aarch64.so.1` still works
  when started as above; linking with `-Wl,--dynamic-linker=/usr/lib/glibc/ld-linux-aarch64.so.1
  -Wl,-rpath,/usr/lib/glibc` makes it start directly.
- Wait for the platform: the mount exists from platform ready on. `[ -x /usr/lib/glibc/ld-linux-aarch64.so.1 ]` is the
  readiness test (the mount point is empty until mounted).
- Root-namespace tools outside the normal root (the dev runtime) use `/proc/1/root/usr/lib/glibc`.

## Consumers

| Consumer | How it resolves glibc |
|---|---|
| GPU compositor (`native/graphics/service.c`) | `/usr/lib/glibc/ld-linux-aarch64.so.1 --library-path /usr/lib/glibc:<driver dir>:<graphics>/lib`; waits until the mount exists |
| RetroArch (`minpocket-retroarch/package/launch.sh`) | `$glibc/ld-linux-aarch64.so.1 --library-path "$glibc:$aliases:$graphics:$mali/lib"`, `glibc=/usr/lib/glibc` only (recorded in the launch plan, `MPLAUNCH3`); refuses to start without it |
| USB/adb tools (`production/usb/usb-debug`) | `/usr/lib/glibc:/usr/lib/minpocket-usb` (own: only libcrypto, libz); waits up to 10 s for the mount, else `NO_SHARED_GLIBC`; `pack-system-image.py` copies no glibc file |
| libmali / libdrm | loaded by the above; their glibc NEEDED entries resolve in `/usr/lib/glibc` |

There is no other source: no consumer falls back to a glibc copy elsewhere. `/usr/lib/glibc` is always the first
directory of the library path, so even an older graphics release that still carries a closure (< 1.2.0-r1) never
gets its copy loaded, and the on-device cache-slot build (`appctl`, `--exclude-regex`) and the Mac stager
(`stage-cache-slot.py`, refuses) never put glibc in a slot.

## Build and install

```sh
production/build-glibc.sh QUALIFIED_LIB_DIR LICENSE_DIR NEW_OUT     # → glibc.runtime (mkfs.erofs from the Buildroot volume)
production/build-graphics.sh QUALIFIED_LIB_DIR LICENSE_DIR NEW_OUT  # → minpocket-graphics 1.2.1-r1 (no glibc, no driver capsule)
python3 production/check-glibc-runtime.py --glibc glibc.runtime --graphics minpocket-graphics.runtime \
    --retroarch RetroArch.app --system-image system.erofs --report REPORT.md
```

Install order on the device: `appctl runtime glibc.runtime` **before or together with** the OS update that has
these consumers (without it the compositor stays on the CPU backend, RetroArch refuses to start and USB debugging
reports `NO_SHARED_GLIBC`), then the RetroArch package with the shared-glibc `launch.sh`, then
`appctl runtime minpocket-graphics.runtime` (it requires `glibc`; RetroArch .73 and older need the closure inside
graphics, so graphics comes last), then restart. The next boot mounts `/usr/lib/glibc`; the boot background rebuilds the cache
slot because the graphics component hash changed (the new slot has no glibc), and the store prune removes the
superseded graphics release with its glibc copy. The OS image must contain the mount point (`pack-system-image.py`).
