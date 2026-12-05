# Cache slots (layout v2)

`cache_a` and `cache_b` are raw 256 MiB partitions that hold a read-only EROFS-LZ4 image. The image is a
**cache derived from what is installed** in the `apps` store, never the source of truth. Apps,
runtimes and cores keep installing and updating independently. The device rebuilds the slot after
changes.

## Contents

```
/slot.json    {"format": 1, "graphics": "<release>", "check_crc32": N,
               "components": [{"id": "minpocket-graphics", "version": "...", "sha256": "<registry hash>"}]}
/check.bin    64 KiB of fixed incompressible bytes (integrity check, see below)
/graphics/<release>/bin, lib   the shared graphics runtime (libmali, libdrm, compositor)
/apps/<id>/<version>/          whole installed packages on the boot-to-game path (today: RetroArch)
```

glibc is not in the slots: it is the shared `glibc` runtime, one compressed image in the store mounted at
`/usr/lib/glibc` before the slot is even mounted (`GLIBC-RUNTIME.md`, T023). The on-device build excludes the glibc
file names even when an older graphics release (< 1.2.0-r1) still carries them; the Mac stager refuses such a release.

`appctl run_app` serves a cached package when `slot.json` lists the app's exact id, version and
registry hash. The app gets its own mount namespace, with the slot copy bound read-only over its
install path. Paths and bytes are the same, so the package needs no change.

A component whose installed version or hash differs from its slot entry makes the slot out of date.
Users of a cached file also compare it with the installed copy (the graphics driver compares sizes),
and fall back to the installed copy until the next rebuild.

## Boot

`native/cache-slot.c` mounts the active slot (`/var/lib/minpocket/applications/cache-slot`: `a` or `b`)
at `/run/minpocket-cache`. A slot is valid only if `slot.json` parses and `check.bin` matches its CRC32.
`slot.json` is small enough for EROFS to store inline in the first block, so on its own it survives
a damaged image. The result is in `/run/minpocket-cache-slot.state`: `ok <slot>`,
`fallback <failed> <used>` or `none <slot> errno=N`.

The graphics driver worker binds `/run/minpocket-cache/graphics/<release>/lib` at
`/run/minpocket-graphics/<release>`. That is the path the compositor and RetroArch already use. Without a
valid slot they use the installed driver in the app store (the LZ4 RAM copy and the `graphics-driver-mode`
switch were removed 2026-12-02, graphics 1.2.1-r1).

## Updates (A/B)

- `appctl cache-slot refresh`: build only when the active slot is out of date. It starts detached at idle
  CPU and I/O priority after `runtime` and `install-system` installs and after every boot.
  It exits at once when the slot is current or a trial is pending.
- `appctl cache-slot build`: bind the installed component directories into a private tmpfs tree (no
  copies), run `/usr/bin/mkfs.erofs` from the system image (`-zlz4hc,12 -C65536 --all-root -T0`, fixed UUID:
  reproducible), then install the result.
- Install: write the inactive slot, read it back, and select it on trial (`cache-slot.trial` names the
  slot to return to). At the next boot a trial slot that fails validation falls back to the previous
  slot. appctl's boot background step restores the selector, or makes a working trial permanent, in a short write window (`apps` is otherwise read-only from boot).
- `appctl cache-slot status | rollback | install IMAGE SHA256`. The Mac tools
  `production/build-cache-slot.sh` and `production/dev/cache-slot-update.sh` remain for development.

Measured on the MP1 (2026-12-01): an on-device build takes 11.6 s for the 29 MB graphics runtime
(14.7 MB image). The driver is ready at about 1.0 s instead of 1.27–1.33 s, and the 23.5 MB tmpfs copy is gone.
With RetroArch in the slot (graphics + 40 MB package), boot-to-game over 6 samples has a median of about 2745 ms
(graphics only: 2814 ms; RAM copy, Stage A: 2841 ms).

A RetroArch update changes the package hash, so RetroArch runs from the installed files until the
background rebuild and the next restart. If RetroArch's own core updater ever writes cores into its
user data, those cores are not in the slot and load from where it wrote them.
