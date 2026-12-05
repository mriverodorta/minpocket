# Native application sessions

System preferences live under `Data/System/Settings/`. The launcher restores volume,
brightness, confirmed display refresh, and audio policy after Data becomes available.
Wi-Fi and SSH preferences use the same typed, atomic file backend. Temporary sleep
and wake states do not replace those preferences. The network service starts SSH
only when its saved preference permits it and Wi-Fi connects.

The settings worker loads and saves outside the rendering and audio threads. It
coalesces changes, synchronizes each replacement and its parent directory, and
flushes pending changes during power transitions. A missing or invalid setting
uses its default without resetting other preferences. System settings access
starts after the second display refresh. `minpocket-settings get KEY DEFAULT` and
`minpocket-settings set KEY VALUE` provide the network controller's typed backend.

The PID 1 supervisor starts the launcher, which owns the physical DRM output
and evdev devices.
The session manager is created after the **second confirmed display refresh**.
The audio process, watchdog core/device, control socket, cgroup mount and application surfaces
are not initialized on the first-frame path. Kernel support and executable bytes
still contribute to kernel/package size; compare complete boot measurements. CPU identification
register files under sysfs also initialize after frame two. CPU capability detection
and frequency/thermal management remain on their original paths. Initial global
per-CPU counter batching computes once under the CPU-hotplug read lock; its
original callbacks still handle subsequent CPU transitions. Production
userspace uses link-time optimization and removes unreachable sections without
removing registered app functions. The boot archive uses Zstandard when the
selected kernel explicitly supports it; older gzip bases retain gzip compatibility.

## Native app contract

Installed packages use the manifest and SDK contract in [APP-SDK.md](APP-SDK.md).
Internal diagnostics can register an approved `mp_app_descriptor` with `mp_session_register`. Descriptors
and their strings must remain alive for the manager's lifetime. IDs are unique,
bounded ASCII names. An app cannot register an arbitrary executable over IPC.
`home` is the built-in launcher session. The installed Tasks `.app` remains a diagnostic timer. ScreenScraper is an independent `.app`
launched from Apps; see [SCRAPER.md](SCRAPER.md) for its worker and cache contract. Extra emulator diagnostics
are installed only in development images.

Managed graphical executables link `libminpocket.so.1` and include the public
`minpocket.h` header:

- `mp_client_open(0)` receives the managed session channel and display surface.
- `mp_client_poll` maintains heartbeats and receives input, focus, lifecycle, and
  presentation acknowledgments. Keep polling during background work.
- `mp_client_begin_frame` returns a writable 960 × 720 opaque `0x00RRGGBB` buffer
  only while foreground and without an outstanding presentation.
- `mp_client_present` submits it. Do not reuse storage before acknowledgment.
- `mp_client_tray`, `mp_client_progress`, and `mp_client_tray_text` publish bounded
  independent status indicators. Busy and hidden states retain their existing
  behavior. Overflow collapses additional app indicators into an overflow count.
- `mp_client_notify` sends a transient system toast from foreground apps and
  managed background services. The session draws it above app content, beneath
  the tray whenever the tray is visible.
- `mp_client_home` returns to Home without stopping background-capable work.
- `mp_client_audio` submits exactly 480 stereo signed-16-bit PCM frames at 48 kHz.
  Queues remain bounded; clients must handle backpressure.
- `mp_client_wait` integrates one auxiliary worker descriptor without missing the
  session heartbeat deadline. Follow it with `mp_client_poll`.

This is a native IPC/surface contract, not a Wayland or X11 server. SDL, RetroArch
and other existing applications need an input/video/audio adapter before they can
use it. No emulator core is included by this change. Emulator lifecycle tests use
separate diagnostic processes, not running games.

## Lifecycle and focus

States are closed, foreground, background, suspended and stopping. Only one app
is foreground. Installed apps with background capability keep running when hidden. Other installed
UI apps suspend until focused again. Returning from an
emulator to the launcher suspends its cgroup. Another emulator can run while the
first is suspended, but starting or resuming a second *executing* emulator is
rejected. Suspension retains RAM and is not a disk save state or reboot restore.
All retained sessions remain subject to the shared memory budget.

A **double tap of M** (`BTN_MODE`) opens or closes the global switcher. Left/right or
L1/R1 select an entry, A focuses it, X asks the selected app to close, and B dismisses the switcher (T109: the
switcher is the SDK task manager). X sends MP_APP_QUIT only; nothing kills the app automatically. The entry shows
"Closing..." and, after 30 s without an exit, "Not responding" with SELECT+X (force close). A worker running a
background job (`minpocket-worker.h`) leaves the app's process group and cgroup for `job<slot>`; closing the app
keeps the job, the status bar shows it, the switcher keeps an entry where A reopens the app on the same worker
channel and Y stops the job. The status bar reserves width only for the theme's named indicators (battery, Wi-Fi,
clock at the far right); app and job indicators are a list shown newest-first to their left while they fit. M never enters
an app's event stream. Power returns to the launcher's power screen. Physical
input devices use `EVIOCGRAB`; only the selected app receives routed events.
Joystick absolute events are forwarded too. Focus changes release held buttons
to the old app and explicitly send current axis values to the new app.

Managed applications use UID/GID 2000, no supplemental groups, no inherited
hardware descriptors and `no_new_privs`. Direct input, display-control and sound
nodes remain root-only. This protects broker ownership; it is not a general
untrusted-code sandbox. Filesystem access remains subject to normal permissions.
ScreenScraper uses a trusted worker for root-owned Data access through a fixed-command
channel on descriptor 5. It does not pass credentials to the unprivileged UI.
Other adapters need their own bounded mediation; do not weaken credential permissions.

The [application bundle foundation](apps/platform/IMPLEMENTATION.md) also supports
ordinary CLI/services under the shared application UID/GID 2000. They use normal
Data filesystem access and cgroups without SDK registration or heartbeat messages.
Installed code/runtime files remain root-owned. They do not gain direct hardware
ownership. CLI/services do not enter the graphical switcher. The [shared SDK](sdk/README.md)
adds graphical `.app` surfaces, focused input, audio/tray integration and switcher
registration beside this headless path. Their process supervisor forwards
termination and captures bounded logs. No service starts merely because it was
installed.

The root-only `/run/minpocket-session.sock` exposes bounded administrative
commands through `minpocket-sessionctl`:

```text
list
start ID
background ID
focus ID
suspend ID
resume ID
stop ID
audio exclusive|mix|mute
switcher
enable ID
disable ID
schedule ID MINUTE HOUR DAY MONTH WEEKDAY
unschedule ID
automation
```

`enable` turns on automatic startup for an installed `service` app, starts it now,
and starts it in the background whenever storage and the boot boundary are ready
or a catalog change installs it. `disable` turns that off and stops the service. A
service stopped with `stop` stays stopped until it is enabled again or started.
In the Apps collection, selecting a headless service opens the same on/off choice
in the shared SDK dialog. `schedule` runs a `cli` or `service` app's manifest
entry in the background on a five-field cron expression in local wall-clock time.
A run is skipped while the previous one is active, and minutes missed while the
device was off or asleep are not replayed. `automation` prints the configuration.
It is stored root-only (0600) in `Data/System/app-automation-v1`; a group- or
world-writable file is ignored.

Development builds additionally accept `inject TYPE,CODE,VALUE` for repeatable
routing tests. Accepted connections, request sizes, processing per iteration and
idle-client lifetimes are bounded. State is reported in
`/run/minpocket-session-status.json`; it contains no credentials or request URLs.

## Services and limits

The rendering service keeps DRM ownership in the launcher. Apps receive shared memory,
not direct display access. Background frame submissions are acknowledged and
discarded. Acknowledgment follows the foreground copy, preventing cooperative
clients from modifying pixels while the broker reads them. IPC geometry and
buffer indices are fixed and validated; malformed clients are terminated.

The separate TinyALSA audio process opens PCM only when an allowed stream has
samples. Exclusive policy plays only the foreground app. Mix policy additionally
allows descriptors explicitly approved for background audio. Muted policy drops
all samples. Ownership changes flush old queues. The software mixer clips sums
to signed 16-bit limits. Its bounded per-stream rings hold at most 80 ms.
The TinyALSA BSD notice is installed with the filesystem.
When idle, the audio process waits for socket traffic or the next report/PCM
close deadline. Incoming audio and policy messages wake it immediately. Queued
playback keeps its five-millisecond polling cadence; a failed PCM open waits for
its retry deadline rather than waking repeatedly during the backoff interval.

The manager checks device permissions once per second to cover late-created
input, display and audio nodes. It changes only character devices whose mode
differs from `0600`. Already-secured nodes keep their metadata unchanged, and
the scan does not follow symlinks or alter directory modes.

The resource service uses cgroup v2 with CPU, memory, process and I/O controls:

| Policy | Foreground | Background |
|---|---|---|
| CPU bandwidth | Uncapped | 20% of one core |
| CPU weight / nice | 100 / 0 | 10 / 15 |
| Protected memory | 128 MiB | None |
| SD read/write limit | Uncapped | 8 MiB/s read, 4 MiB/s write |

Each ordinary app has a 192 MiB memory limit. An emulator has a 700 MiB limit.
All managed apps share a 768 MiB parent limit. Each app permits at most 64 tasks,
64 file descriptors and 768 MiB of virtual address space. Suspended sessions
still consume memory. Foreground apps use OOM adjustment -500; background apps
use +500 so memory pressure favors retaining the selected app. I/O limits target the **parent SD block device**, not its
Data partition. Until cgroup setup succeeds, app startup is rejected while the
launcher remains available. Core input/rendering, audio and watchdog services
stay outside the app limits.

The recovery service reaps app processes and kills remaining descendants through
`cgroup.kill`. Foreground exits restore the launcher. Socket closure gives an
exiting process a short grace interval before escalation. Missing foreground
heartbeats trigger termination after six seconds; background apps get fifteen
seconds. Suspended apps are exempt. Audio service failure has bounded restarts;
its heartbeat is monitored separately. The recovered launcher keeps its Home
selection and cached artwork.

The watchdog is an independent process. It starts after frame two and arms the
DesignWare hardware watchdog. A requested 30-second margin rounds to **44 seconds
on this MP1**. The launcher sends health packets every 500 ms. Missing packets for fifteen
seconds latch a fault, attempt a read-only Data remount, and stop feeding hardware.
A pending DRM page flip beyond five seconds suppresses health packets. Repeated
or unrecovered audio-service failure also suppresses them. A kernel panic has a
five-second reboot setting. Before the second frame, these runtime checks are
not active.

`/run/minpocket-watchdog.json` and `/run/minpocket-audio.json` report service state.
A stopped watchdog process causes a hardware reset without a userspace reboot
command. An abnormal restart can still interrupt unsaved application work;
application-specific save/resume behavior belongs in each adapter.

## Verification

`native/tests/session.c` checks global-key interception, focused/analog routing,
single-emulator policy, suspended sessions, tray states, saturation and audio
permissions. It also covers a timestamp regression: a newly created app must not
expire when its heartbeat is newer than the current event-loop timestamp.
Audio deadline checks cover idle reporting, queued playback, retries and PCM
closure. Device checks cover repeated scans, permission repair, replacement
nodes and skipping symlinks, regular files and directories. These checks create
temporary character nodes and therefore need Linux `CAP_MKNOD`.
Run Linux checks with AddressSanitizer and UndefinedBehaviorSanitizer.

Device qualification exercises actual child processes, background advancement,
cgroup freezing, crash recovery, resource files, unprivileged device denial,
silent PCM routing, mute/mix/exclusive policies, memory-limit OOM recovery and
hardware watchdog reset. Compare three warm boots before and after deployment;
report cold-boot timing separately when measured.

## Installed packages

The installer publishes the protected `ID.entry/record` catalog after frame two.
Discovery uses only this installed catalog, never executable paths from Data
`.pak` directories. Home remains the sole built-in session. ScreenScraper, Tasks,
and optional diagnostics use ordinary ZIP `.app` manifests and pinned SDK releases.
The switcher lists Home, ready open GUI sessions (also while closing) and closed apps with a running background job. See [APP-SDK.md](APP-SDK.md)
for packaging, scoped files, events, scheduling, tray text, and supervision.

## Resident hosts during shutdown

Normal gameplay return keeps a resident host available. Sleep also keeps it. During a requested shutdown, checkpoint preparation finishes before the session requests application exit. After the gameplay worker reports `MP_APP_RESIDENT_FINISHED`, the session terminates the now-idle resident host through its existing bounded stop path. The application PID must be reaped before storage can become idle. This generic lifecycle does not contain a core or game list. Critical-battery bypass, storage-worker failure/deadline handling and writable restoration remain independent.
