# Selected-game preparation

`game-prepare.c` is a non-rendering launcher helper. It warms the operating system's file cache and never starts an emulator or owns display/audio/input resources.

The Home adapter returns a playable card only while the actual game list/card has focus. Console tiles, navigation, apps, settings, text entry, screen-off and power flows cancel preparation. The session resolves the existing catalog's RetroArch version and the same default core used by game launch. It selects the matching Mali/musl core path. No new runtime API or private UI component is introduced.

Create the helper only after both confirmed boot display refreshes and after the saved theme/catalog are ready. A selection must remain stable for 500 ms. A single low-priority thread reads 64 KiB chunks, capped at 4 MiB of core data and 8 MiB of cartridge data. Disc containers have a 1 MiB cap. It does not extract archives or follow playlist/cue references. Core/content file identities prevent repeated reads of an unchanged recent selection. Changes to size, inode, modification time or change time invalidate the hint.

Changing selection or starting an app cancels through an atomic generation. The UI never joins or waits for storage I/O. Cancellation takes effect after the currently pending read chunk. Read-only opens validate regular files, use close-on-exec descriptors, and reject final symlinks; ROM opens use the shared validated library traversal. Missing media, a missing core or allocation failure must not prevent ordinary launch.

The thread sleeps on a condition variable after completion. It performs no periodic polling, uses a 64 KiB work buffer, and leaves cached pages reclaimable by the kernel. This is not a persistent emulator service. `game_prepare` in the existing session status reports completed jobs, cancellation, identity-cache hits, bytes read and active state. These counters establish bounded work; they are not battery measurements.

Synthetic checks:

```sh
cc -std=c11 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Werror \
  -Wno-misleading-indentation -pthread -DMP_GAME_PREPARE_SETTLE_MS=40 \
  -Inative native/tests/game-prepare.c native/game-prepare.c \
  -o /tmp/check-game-prepare
/tmp/check-game-prepare
```

The checks use temporary synthetic files. They cover moving selections, cancellation, per-file read caps, repeated idle calls, file identity invalidation, missing files, traversal/symlink refusal and teardown.

Resident emulator packages own core preparation. Root retains the existing bounded selected-content cache hint by passing an empty core path. The worker performs no core open/read in that mode. This keeps the launch hint independent from emulator core ownership.
