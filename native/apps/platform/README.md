# MinPocket application platform contract

Status: approved version 1 target contract. The [implemented application platform](IMPLEMENTATION.md) documents the currently supported subset and its verification boundaries.

This contract defines independently distributed `.app` bundles, ordinary Linux execution, optional MinPocket integration, and shared on-demand runtimes. All installed graphical applications use the shared SDK and `.app` execution path. The [shared SDK](../../sdk/README.md) now provides native graphical integration and Python/Lua/Rust bindings. SDL and additional runtime profiles remain future work; schema validation alone does not imply backend availability.

The implementation baseline remains [APP-SDK.md](../../APP-SDK.md) and [SESSION.md](../../SESSION.md). The future runtime catalog and dependency policy are in [shared-runtimes.md](shared-runtimes.md). The [manifest schema](manifest.schema.json) and [examples](examples/) define the proposed bundle interface.

## Invariants

- Keep the current native launcher, musl system, hardware ownership, and saved-Home boot path.
- Start app discovery, application storage, dependency resolution, installation, runtime setup, and user services only after the second confirmed display refresh.
- Measure kernel initialization and added boot-payload bytes separately. Deferral does not prove unchanged boot time.
- Do not require a MinPocket packaging program, client library, registration message, or heartbeat for ordinary commands and services.
- Keep one foreground GUI, selected background services, optional suspended games, and one executing emulator.
- Preserve the global double-tap function-button switcher. List open GUI sessions, not all installed applications.
- Keep an app store, full distribution environment, glibc compatibility, and automatic repository updates outside the initial implementation.

## Bundle format

A distributable is one ZIP file named `Example.app`. ZIP magic identifies the archive; the extension alone is insufficient. The archive contains `manifest.json` directly at its root, not inside an additional directory.

```text
Organizer.app                  ZIP archive
  manifest.json
  launch.sh                    optional shell entry
  bin/organizer                optional native entry
  lib/                         optional private libraries
  assets/                      images and other resources
  icon.png                     optional ordinary PNG or JPEG icon
  licenses/                    applicable notices and license texts
```

Developers may use ordinary ZIP tools. A MinPocket helper may validate and assemble bundles, but must never be the only way to produce one. Icons use ordinary formats; the OS creates its own prepared icon cache after the display boundary. Missing artwork uses a built-in fallback.

The installer accepts normal files, directories, and safe package-internal symbolic links. It must reject absolute paths, traversal, duplicate normalized paths, escaping link targets, device files, FIFOs, sockets, setuid/setgid bits, and writes through links during extraction. Preserve safe relative symlinks and normal executable modes. Because some ZIP tools discard executable modes, the installer explicitly marks the declared native entry executable; interpreted entries need only be readable. Apply extraction limits to expanded bytes, file count, paths, and available storage before publishing an installation. Limits must be documented and configurable; the old 64 MiB RAM-staging limit is not the new platform contract.

## Manifest

`format` versions this manifest independently from the existing SDK protocol. `target` identifies the CPU/libc platform. Runtime ABI numbers identify compatible families, not arbitrary upstream package versions.

```json
{
  "format": 1,
  "id": "org.example.organizer",
  "name": "ROM Organizer",
  "version": "1.0.0",
  "target": "minpocket-aarch64-musl-v1",
  "kind": "cli",
  "icon": "icon.png",
  "entry": {"path": "launch.sh", "args": [], "cwd": ".", "interpreter": "shell:sh"},
  "requires": {"base": 1, "shell": 1},
  "background": false
}
```

| Field | Contract |
|---|---|
| `format` | Required integer `1`. Unknown formats fail before execution. |
| `id` | Required lowercase application identity, 3–96 ASCII characters. Stable across updates. |
| `name` | Required display name. |
| `version` | Required three-part version with optional prerelease/build suffixes. Never use filenames to identify updates. |
| `target` | Required `minpocket-aarch64-musl-v1`; no implicit x86, ARM32, or glibc translation. |
| `kind` | Required `ui`, `cli`, `service`, or `emulator`. GUI kinds require a display integration. |
| `entry.path` | Required package-relative regular file after safe link resolution. |
| `entry.args` | Argument array, passed literally without shell evaluation. Default empty. |
| `entry.cwd` | Package-relative working directory. Default package root `.`. |
| `entry.interpreter` | Optional `RUNTIME:COMMAND`, such as `shell:sh` or `python3.12:python3`. Both must exist in the resolved runtime. |
| `requires` | Required map from runtime ID to ABI generation; includes `base: 1`. Installation resolves exact releases. |
| `icon` | Optional package-relative MPS artwork. Used by the switcher and as a fallback in Apps. |
| `banner` | Optional package-relative MPS artwork that fills the Apps grid tile. Author at 240 × 144 for the MP1. |
| `background` | Optional boolean, default false; service kind requires true. This never enables startup automatically. |
| `integration` | Optional display/audio/tray/event interfaces. Defaults to no MinPocket integration. |
| `restart` | Optional `never` or `on-failure`; restart requires background capability. |
| `activation` | Optional `interval_seconds`, `daily` HH:MM, or `on_event` topic. Background capability and corresponding integration permissions are required. |
| `color` | Optional `#RRGGBB` fallback icon color. |
| `extensions` | Optional application-specific object; unknown standard fields fail validation. |
| `modules` | Optional named executable module declarations. See [module preparation](../../sdk/MODULES.md) for exact bounds and pending qualification. |

App artwork supports indexed MPART1, RGB MPART2 and ARGB MPART3 files up to 320 × 200.
MPART3 uses the MPART2 layout with alpha in the high byte (`0xAARRGGBB`). Keep a
suitable color under transparent pixels: surfaces without alpha (Apps tiles) show the
RGB values, while the task switcher blends the icon over its panel. Older OS releases
reject MPART3 artwork, so packages using it should require an OS with this support.
The launcher reads artwork on demand when it opens Apps or the switcher.

A service can declare `integration.display: "minpocket-v1"` for an on-demand
interface. It requires the shared SDK and tray integration. The service appears
in Apps and the app switcher after it opens its session and publishes visible
tray activity. Hiding that activity removes both entries.

Reserve `home`, `system`, `system.*`, and `minpocket.*` identities for OS components. The OS reserves `scraper` (the Scraper's ID before 1.6.0; it is now `org.minpocket.scraper`, and installing that retires the old app and moves its state), `tasks`, `test-emulator`, `test-emulator2`, and `test-worker` for qualified first-party bundles. The ordinary installer rejects them. A protected installation record, never a manifest flag alone, authorizes the fixed ScreenScraper credential worker. Reject duplicate IDs unless the user explicitly installs an update of the existing app.

The schema validates structure. The installer also checks files, link resolution, identity reservations, interpreter declarations, runtime availability, ELF architecture, `PT_INTERP`, and the dynamic dependency closure. It must check runtime-loaded plugins as declared package resources; `DT_NEEDED` inspection alone cannot discover every `dlopen` dependency.

## Standard execution

Execute native entries normally with `execve`, preserving their declared argument vector. Respect the ELF interpreter. Do not prepend the current hardcoded musl loader to every application, and do not append an undocumented application-ID argument. Reject incompatible interpreters with a clear compatibility error. A compatible static executable needs no dynamic library pack beyond the base platform declaration.

For explicit interpreted entries, resolve the runtime command and pass the entry path followed by `entry.args`. For ordinary script entries, also support a valid shebang. Provide `/bin/sh` after deferred shell activation, and expose runtime commands through the managed `PATH`. The manifest must declare every interpreter even when a shebang selects it. Do not require executable shebang lines for explicit interpreter entries.

The shared shell contract is POSIX `sh` with the published BusyBox applet/option list. Bash syntax and GNU-specific flags are not implicit promises. Add Bash or other interpreters only as separately tested runtime targets.

Provide `MP_APP_ID`, `MP_APP_VERSION`, `MP_APP_ROOT`, `MP_DATA_ROOT`, and the XDG directories below. Set a stable per-app `HOME`. Set `LANG=C.UTF-8` only after validating the shipped locale behavior. Otherwise document the actual supported locale. Never inherit developer secrets, administrative sockets, physical hardware descriptors, `LD_PRELOAD`, or unrelated application descriptors.

Filesystem and network operations use ordinary Linux APIs under one unprivileged application account. That account may organize ROMs and artwork, read/write user files, and contact network services. Keep the OS image, executable installations, shared runtimes, and system provisioning root-owned. A shared application account is not a security boundary between applications; apps can access other app-owned files. Never promise per-app secrecy without a different isolation model.

User-entered app credentials belong in that app's protected configuration, not inside public bundles. Root-owned Wi-Fi provisioning and development SSH identities remain outside ordinary application access. Do not copy existing private development configuration into public runtime packs.

## Storage and paths

Storage layout v2 (`native/storage-layout.h`; layout v1 with its growing ext4 image on exFAT Data was retired on 2026-12-01): the app store is the fixed-size ext4 `apps` partition, user data is the ext4 `data` partition at `/media/Data`, and an optional exFAT `games` partition (SD only) appears at `/media/Games`.

`apps` is mounted read-only at `/var/lib/minpocket/applications` after the second refresh. `/usr/sbin/e2fsck` runs only when the ext4 superblock reports an unclean unmount, errors or pending journal recovery. A normal boot never writes to `apps`: seeding from the system image runs only when `registry/seed.stamp` differs from the image (after an OS update) or something is missing (fresh card), inside a short read-write window. Installs, rollbacks and cache-slot selector changes open the same kind of window. OS runtimes (SDK, UI, style, themes, shell, zlib) are provided by `/usr` and registered with root `/usr`; the store holds apps and optional runtimes only.

```text
Data/Apps/Example.app                      copied distributable
Data/System/RuntimePacks/                         optional offline runtime archives
Data/Roms/                                game library (legacy Data/Games/ also supported)
Data/System/AppData/APP_ID/                       portable user documents and exports

/var/lib/minpocket/applications/
  installed/APP_ID/VERSION/                root-owned immutable package files
  runtimes/RUNTIME_ID/ABI/RELEASE/          root-owned immutable shared runtime
  registry/                               root-owned descriptors, locks, active versions
  staging/                                incomplete installations, never executable
  user/APP_ID/home/                        HOME
  user/APP_ID/config/                      XDG_CONFIG_HOME
  user/APP_ID/data/                        XDG_DATA_HOME
  user/APP_ID/cache/                       XDG_CACHE_HOME, disposable
  user/APP_ID/state/                       XDG_STATE_HOME, durable app state
  logs/APP_ID/                             bounded stdout/stderr and lifecycle logs
```

Use `MP_DATA_ROOT` rather than hardcoding the SD mountpoint. Emulator bundles receive `MP_SAVE_ROOT` and `MP_STATE_ROOT` on primary Data, including when the ROM is on SD2. Keep executable files and symlink-sensitive settings in ext4. Put large portable files on Data. Uninstall preserves app settings and user documents unless the user separately requests their deletion. Garbage collection may remove disposable caches and unreferenced installations only.

An installation never copies the entire app into RAM at each launch. The kernel loads executable and library pages as required. Do not preload every runtime, scan its complete contents, or start interpreters when simply opening Home.

## Installation and updates

1. Discover bundles after Data and application storage become available. Coalesce filesystem events; do not rescan the entire card on every UI tick.
2. Read bounded metadata and display a pending-install entry. Replacing an archive never immediately executes its content.
3. Validate and extract into a private staging directory. Resolve the dependency graph from the local catalog or explicit offline packs.
4. Show missing dependencies and requested storage before any network retrieval. No app store or automatic network access is required for local installation.
5. Validate exact runtime artifacts and publish an installation lock. Commit synchronized files and registry updates through atomic replacements on the same ext4 filesystem.
6. Activate the new app version for its next launch. Keep the current process and its runtime lock until it exits.
7. Preserve the previous working version for rollback. Remove old artifacts only after installed versions, rollback versions, and running sessions release them.
8. A store runtime release (`appctl runtime`) re-pins every app, rollback and dependent runtime record that pins the same runtime ID and ABI, with the new release's own transitive pins, so their next launch uses it (owner decision 2026-12-04, T115; the boot cache slot holds only the active graphics release). History records of apps are re-pinned too: the session launches an app by its pinned version, which reads `history-app-<id>-<version>.json`. A running process keeps its mapped release until it exits; the old release is pruned once nothing pins or maps it.

Do not execute bundle installation scripts as root. If app-owned initialization is needed, run the normal entry under the app account after activation. CRC/hash checks detect corruption; they do not authenticate publishers. Future signed repositories must verify signed metadata and artifact digests before activation. A user may explicitly install a local unsigned bundle, with its origin recorded.

## Optional integration and lifecycle

Ordinary CLI programs and services need no SDK connection. Supervise their process group/cgroup, exit status, logs, resource usage, stop timeout, and restart policy. A process that needs no UI must not fail because it sends no display handshake or heartbeat. A blocked process is not automatically a crashed process.

Launching `cli` keeps Home visible while the command runs; its output goes to the log viewer. CLI kind does not imply a terminal emulator, interactive stdin, keyboard UI, or a switcher entry. A program requiring an interactive terminal needs a separately supported terminal GUI. The supplied examples are manifest fixtures, not runnable application bundles.

GUI applications declare either `minpocket-v1` or `sdl2-v1` display integration. The shared SDK implements `minpocket-v1`. The installer and `app-exec` accept `sdl2-v1` for `ui` apps that require `sdl2: 1`; the qualified `sdl2` runtime pack is still pending. Existing SDL binaries do not become compatible merely by installing SDL. The SDL backend must route presentation, controller input, audio focus, and lifecycle events through MinPocket. Direct DRM/input/audio ownership remains unavailable to ordinary apps. Do not claim X11, Wayland, OpenGL ES, or Vulkan compatibility in this contract.

Version the display/audio/input/tray/event interfaces independently. Keep current SDK clients working through an adapter during migration. Tray and event support remains optional for CLI/services and optional beyond required display routing for GUI clients. Provide an optional command-line bridge for scripts; do not require C bindings for status updates.

Keep the states `starting`, `foreground`, `background`, `suspended`, `stopping`, `exited`, and `failed`. A GUI becomes switchable after display registration. A background-capable GUI may keep working while hidden; a hidden foreground-only GUI may be suspended. Headless services never enter the switcher. Continue the single-executing-emulator rule. On foreground exit or crash, recover Home without losing its selection.

Provide graceful stop followed by a bounded forced stop. Drain/release display and audio ownership. Route global key gestures before application input. Preserve resource controls, but qualify their limits for interpreter-heavy apps; current fixed limits are not proof that Python or large multimedia apps fit.

## User services and scheduling

Service definitions specify an application ID, a literal command/argument array or the app's manifest entry, working directory, restart policy, and stop timeout. These run as the application account. Installation registers availability; only the user can enable automatic startup. Keep supervision separate from the display SDK and allow normal foreground daemon processes. Discourage self-daemonizing commands so the supervisor can track the actual work.

Schedules invoke commands or app entries, not SDK-only callbacks. The future visual scheduler edits the same persisted configuration. Define timezone, daylight-saving behavior, overlap policy, missed-run policy, and output retention before shipping it. Initial default: local wall-clock cron, skip powered-off runs, no overlap, no device power-on promise, and no automatic startup without user activation. Filesystem watching may use normal `inotify`; optional MinPocket events provide system state and tray integration. Existing SDK callback schedules need a migration path, not silent reinterpretation.

Implemented (T046): service enable/disable and command schedules with the initial defaults above, persisted in `Data/System/app-automation-v1` and edited through the Apps screen dialog (services) or `minpocket-sessionctl` (see [SESSION.md](../../SESSION.md)). Schedules run the manifest entry with its manifest arguments. Per-schedule literal arguments, working directories, timezones other than the system one, output retention beyond the per-app log, and a visual schedule editor are not implemented: arguments need a new `app-exec` argument contract, and the editor needs an SDK time/cron picker component.

## Qualification and implementation order

1. Storage creation, growth, interruption recovery, ownership, mount failure, and full-card behavior.
2. Shared base/shell and ordinary native, static, and shell entries without SDK registration.
3. Manifest validation, safe ZIP extraction, installation locks, updates, rollback, logs, and offline installation.
4. Shared native-library packs and dependency conflict checks.
5. Python/Lua runtimes, then the SDL backend and public integration adapters.
6. User service definitions, visual service controls, and command-based schedules.

Measure unchanged Home boot, deferred infrastructure readiness, first installation, first app launch after boot, cached app launch, app/private/shared memory, RAM-backed files, settled idle CPU, background interference, and shutdown/recovery separately. Compare the same power source, governor, display mode, content, and cache state. Keep warm and cold boots separate. A successful schema check is not device qualification, a security audit, a license audit, or an upstream vulnerability audit.

## References

- [Linux executable and script execution](https://man7.org/linux/man-pages/man2/execve.2.html)
- [Loop devices](https://man7.org/linux/man-pages/man4/loop.4.html)
- [Loop capacity updates](https://man7.org/linux/man-pages/man8/losetup.8.html)
- [Ext4 resizing](https://man7.org/linux/man-pages/man8/resize2fs.8.html)
- [BusyBox purpose and configurable utilities](https://busybox.net/about.html)
- [SDL backend porting](https://wiki.libsdl.org/SDL2/README/porting)

## Packaged resident emulators

See [RESIDENT.md](RESIDENT.md) for the opt-in managed resident lifecycle. The package owns core preparation; the OS starts declared activation only after the second confirmed refresh and grants AV only for a focused game worker. No client-library ABI changes are required.
