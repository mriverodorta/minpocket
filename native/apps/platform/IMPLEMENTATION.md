# Application bundle foundation

Optional [runtime-image declarations](RUNTIME-IMAGES.md) now have installer validation and strict backing-file opens. Managed producer/transport/helper activation and boot qualification remain pending; manifest acceptance does not enable this launch path.

The MP1 implementation supports ZIP `.app` bundles for ordinary command-line programs, foreground-mode services, and graphical applications through the [shared SDK](../../sdk/README.md). They use normal Linux filesystem operations under the shared unprivileged application account, UID/GID 2000. CLI/services do not require SDK registration, display messages, or heartbeats.

This is the first implementation of the [platform contract](README.md). ScreenScraper and the optional task diagnostics use installed `.app` bundles and the shared SDK. To include the diagnostics in a test image, run `MP1_INCLUDE_DIAGNOSTIC_APPS=1 production/build.sh --dev`. The link-in SDK and `.pak` execution/discovery path are removed. Their display, audio, input, tray, file, event, scheduling, and recovery capabilities remain available. Other toolkit adapters, the `sdl2` runtime pack, per-schedule command arguments and a visual schedule editor, additional interpreter profiles, the complete shared-library catalog, and repository distribution remain separate implementation work.

## Boot and storage

The session manager starts the administrative storage helper only after the second confirmed display refresh and Data mounting. The kernel registers loop support through that same second-refresh gate. It pre-creates no loop devices. The installer, BusyBox, ZIP/JSON libraries, filesystem tools, and application dependencies are packed into the existing late-load region outside the FIT. They do not enter the boot initramfs.

The helper creates `Data/System/.minpocket/applications.ext4` at 1 GiB and mounts it at `/var/lib/minpocket/applications`. Installation grows it in 1 GiB increments when needed. It checks both Data and ext4 capacity before extraction. Image creation/growth can be slow on the SD card and remains independent of first-frame timing. It never shrinks automatically.

The same ext4 filesystem provides the native `/tmp` directory and the `Data/tmp` view. The platform clears temporary files once per boot, sets root ownership and mode 1777, then mounts both paths before app startup. The private developer SSH environment keeps its own temporary directory.

Creation and growth use recovery markers. Uncommitted creation files are replaceable only when a recognized creation marker exists. Growth retains the old filesystem until allocation succeeds, updates the existing loop device capacity, and uses `EXT4_IOC_RESIZE_FS` through the mounted filesystem. This preserves the kernel's prohibition on raw writes to mounted block devices. On restart, the helper completes recorded allocation/resize work or leaves application storage unavailable while Home remains usable. This is not qualification against every physical power-loss scenario.

exFAT uses volume-wide ownership. Data therefore mounts with `uid=2000,gid=2000,umask=0007`. Before exposing applications, the helper hides `.minpocket` behind a root-only tmpfs mount. A separate root-only bind view permits administrative access to the backing image. Ordinary apps can organize user content but cannot open the backing image through the public Data path. The OS and installed program/runtime files remain root-owned. Applications share an account; their user files are not isolated from each other.

## Bundle installation

Place `manifest.json` at the ZIP root, along with the entry and supporting files. The distributable may use the `.app` extension with ordinary ZIP tools. Preserve Unix executable attributes for supporting executables; the installer explicitly marks the declared entry executable when ZIP tools omit its mode. The complete future contract schema is [manifest.schema.json](manifest.schema.json).

The implementation accepts `cli`, `service`, `ui`, and `emulator`, format 1, and `minpocket-aarch64-musl-v1`. It limits identities to 40 ASCII characters, names to 79 UTF-8 bytes, and versions to 31 bytes for compatibility with the existing session catalog. These bounds are narrower than the complete future schema. Native entries must be AArch64 ELF with the musl interpreter or compatible static linkage. `/bin/sh` shebangs require `shell: 1`; explicit `shell:sh` entries also work. Other interpreter commands become available only when a qualified runtime supplies them. Graphical applications require `minpocket-sdk: 1` and `display: "minpocket-v1"`, or (`ui` apps only) `sdl2: 1` and `display: "sdl2-v1"`. For `sdl2-v1`, `app-exec` sets `SDL_VIDEODRIVER=minpocket` and `SDL_AUDIODRIVER=minpocket`, so SDL2 from the `sdl2` runtime presents, reads input and plays audio through the session protocol. Services, emulators and direct AV keep `minpocket-v1`. Unknown integration requests fail explicitly. The `sdl2` runtime pack itself is not built yet: it is SDL2 2.32.10 with the MinPocket backend from `minpocket-retroarch/backend` (`scripts/prepare-sdl.py`), and it must pass the SDL qualification list in [shared runtimes](shared-runtimes.md) on the device before it ships. Until then, `sdl2-v1` apps show as needing the `sdl2` runtime.

The actual installer checks traversal, absolute paths, duplicate paths, unsafe links, unsupported file types, encrypted archives, expanded-size limits, JSON structure, duplicate JSON keys, CPU/libc compatibility, interpreter declarations, and installed runtime availability. It does not yet validate every dynamic symbol, plugin, or cross-provider SONAME combination. Packages remain trusted native software, not a hostile-code sandbox.

Administrative commands run through the existing root-only runner:

```text
/sbin/minpocket-appctl status
/sbin/minpocket-appctl runtime /media/Data/System/RuntimePacks/Example.runtime
/sbin/minpocket-appctl install /media/Data/Apps/Example.app
/sbin/minpocket-appctl rollback org.example.organizer
```

`/sbin/minpocket-appctl` mounts the `/usr` system image if needed and runs `/usr/sbin/appctl`. Apps start through `/usr/libexec/minpocket-app-exec`, which becomes the app. The `apps` partition has a fixed
size (storage layout v2). These commands run in the native OS mount namespace. The separate development SSH filesystem is not that namespace. The graphical installation workflow and the unprivileged installation request bridge use `inspect`, `pending` and `install-checked` (see below).

Installation copies an archive into protected staging, computes SHA-256, validates and extracts it, and publishes immutable versioned files plus an exact dependency lock. Hashes detect content changes; they do not authenticate a publisher. A running app keeps its version. The next launch uses the newly activated record. Rollback switches the active record without overwriting program files. Each app keeps its active version and at most one fallback (the rollback record); every install removes other versions, their history records and store runtime releases that no kept record pins. A version that a running process still uses (its executable, working directory or a mapped file is under the version folder, e.g. an app's idle warm service) or whose declared runtime-image backing is still share-locked by a live mapper is kept and recorded in `registry/prune-pending`; the next prune removes it, at the latest in the write window of the next boot (`check-store-prune.sh`). After a catalog change the session stops an idle warm service that still runs a replaced version, so the next launch starts the new one. A general uninstall UI is not implemented yet.

Installed entries appear in the existing Apps catalog after deferred discovery.

### Pending installs, review and install requests (T046)

Copying a `.app` into `Data/Apps` shows a pending-install card after the installed apps in Apps (`Install NAME`, `Update NAME` or `Cannot install NAME`). After storage readiness, the session watches `Data/Apps` with inotify, coalesces changes for 500 ms and runs `appctl pending` (idle CPU/I/O priority, never while an emulator presents). It inspects at most 16 archives and writes `/run/minpocket-pending-apps`. Archives installed at the same or a newer version are omitted. The inspection reads only the ZIP directory and the root `manifest.json` (at most 64 KiB), hashes the archive and sums expanded sizes. It never extracts or executes package content.

Selecting a card opens the shared SDK dialog (`mp_ui_dialog`, the same component as Settings) with the name, version, required storage and missing runtimes. The dialog belongs to the session and is modal over Home or the requesting app. `appctl inspect FILE` prints the same key=value block for one archive. A missing runtime with a matching or newer `.runtime` pack in `Data/System/RuntimePacks` is listed as `Also installs ...`. Without a pack, the dialog is information only: `Missing: ID MINIMUM. Copy the .runtime packs to System/RuntimePacks.` No network retrieval exists.

Accepting runs `appctl install-checked FILE SHA256`. It installs the offline packs for missing runtimes first, then the archive only if its SHA-256 still equals the reviewed one. Result toasts and the system journal record the outcome. Unprivileged apps ask through `MP_SYSTEM_INSTALL_REQUEST` (foreground only; paths under Data, Games or SD2 without hidden or dot components). The session runs `appctl inspect` first. Every archive read in these commands uses the application account's file permissions (`setfsuid/setfsgid 2000`) through one descriptor. The administrative `install FILE` command is unchanged.

Host checks: `check-install-review.sh` (production builder) and the session `install_flow_test`. Device qualification: T052.

Graphical `.app` applications enter the display/controller/audio/tray/switcher path through the shared C SDK. No alternative legacy runner remains.

## Shared runtimes

An application can add a `runtime_minimums` object with minimum release strings
for dependencies it already lists in `requires`. The installer checks the active
releases before it locks the dependencies. An installed application retains its
locked releases when a newer runtime becomes active.

The qualified system tool bundle supplies one shared BusyBox 1.37.0 shell runtime. The base loader/libc is the existing OS musl installation. The installer refuses arbitrary replacement of system base/shell runtime releases. The SDK and initial Python 3.12, Lua 5.4, libffi, zlib, and compiler-support packs now have build recipes and device-tested bindings. Other [catalog entries](shared-runtimes.md) remain support targets.

A custom `.runtime` is a normal ZIP with `runtime.json` at its root:

```json
{
  "format": 1,
  "id": "example.shared",
  "abi": 1,
  "release": "1.0.0",
  "requires": {"base": 1},
  "commands": {},
  "libraries": ["lib/libexample.so.1"]
}
```

Runtime commands map command names to safe package-relative executable paths. Shared libraries reside under `lib/`. Apps request the runtime ID/ABI in `requires`. Runtime dependencies resolve transitively. Locks pin each exact release, root, and archive digest. The installer rejects graphs that require different releases of the same runtime ID. Updating a runtime does not mutate an installed app's lock. Multiple installed apps reuse the same runtime directory. Incompatible/private dependencies may still require separate files.

The runtime command set, source pins, and planned language versions remain documented in [shared-runtimes.md](shared-runtimes.md). Full feature/symbol qualification, authenticated distribution, and license/source delivery checks remain requirements before publishing additional runtime packs.

## Execution and recovery

The runner joins the existing application cgroup before invoking the native app helper. The helper resolves immutable program/runtime paths and normal arguments, establishes HOME/XDG directories, closes inherited administrative/hardware descriptors, removes supplemental groups, and drops to UID/GID 2000 with `no_new_privs`.

A blocking unprivileged supervisor bounds stdout/stderr logs to approximately 1 MiB per app and preserves the app's exit status. It consumes no polling CPU while waiting. It forwards termination to the application's process group, allowing normal graceful shutdown before the existing session timeout forces cgroup termination. Apps should run services in the foreground instead of self-daemonizing.

Use the existing root-only `minpocket-sessionctl start ID`, `stop ID`, `list`, and resource controls. CLI/services keep the launcher visible and never enter the graphical switcher. Graphical apps receive shared surfaces and focus-specific input, enter the switcher, and retain the existing heartbeat/recovery policy. Headless native programs remain exempt from SDK heartbeat requirements. Installing a service does not enable automatic startup; the owner turns it on in the Apps screen or with `minpocket-sessionctl enable ID`, and `schedule ID CRON` runs `cli`/`service` apps on a local cron schedule without overlap or replay of missed runs (T046, [SESSION.md](../../SESSION.md)). Logs live under the application's name in the managed `logs/` directory.

## Verification

`native/tests/app-bundles.py` exercises the actual target validator in its build root. Session checks cover input routing, switching, audio policy, discovery, file descriptors, event/watch/schedule policy, and protocol handling. Device checks use synthetic files, programs, and shared libraries rather than personal ROMs.

Qualification records must distinguish first-frame boot, deferred storage readiness, first/cached application readiness, installation/growth, available RAM, and settled idle CPU. Keep USB power, governor, panel mode, saved Home, and warm/cold boot conditions explicit. Do not infer unchanged boot performance solely from the deferred design.

## First-party migration

The qualified late tool bundle seeds the shared SDK runtime and ordinary ZIP
ScreenScraper/Tasks bundles after the second refresh. Development images also seed
the three emulator/worker diagnostics. Their installed files, dependency locks,
and catalogs use the same application platform as independent bundles. Immutable
history records permit exact reactivation without overwriting installed releases.
A newer trusted first-party app remains active across OS reboots.

The root-only `install-system FILE.app` operation installs an authorized first-party
update. It is not exposed as an application permission. Only a protected system
record for `scraper` permits its fixed root worker on descriptor 5. The frontend
uses UID/GID 2000, shared graphics, and the normal application cgroup. Credentials
remain outside its archive, environment, and process memory. Generic applications
receive no credential-worker descriptor.

The generated protected catalog uses `ID.entry/record`; applications supply only
`manifest.json`. Discovery ignores user `.pak` directories. A manifest fingerprint
prevents repeated catalog/icon writes on unchanged boots. The readiness report
marks `ready=true` only after storage, runtime activation, and catalog publication.

JSON manifests now retain `restart`, interval/daily/event activation, library-read,
and approved background-audio requests. The session broker still enforces topic
ownership, scoped paths, job limits, focused input, and exclusive/mix/mute policy.

The qualified native resident-emulator extension is documented in [RESIDENT.md](RESIDENT.md). It adds explicit activation/control messages without changing existing client message numbers or raw-AV qualification.
