# MinPocket application SDK

The supported application format is an ordinary ZIP `.app` with `manifest.json`
at its root. Graphical applications include `minpocket.h` and link the shared
`libminpocket.so.1`. The former link-in client and executable `.pak` path are
removed. ScreenScraper and the task diagnostics use this same installed format.

See [the C and language API](sdk/README.md), [the implementation](apps/platform/IMPLEMENTATION.md),
[the target manifest contract](apps/platform/README.md), and [session policy](SESSION.md).
The implementation document identifies current limits and unavailable backends.

## Bundle and execution

```text
Example.app                   ordinary ZIP
  manifest.json
  app                         ARM64 musl executable
  icon.mps                    optional prepared icon
  assets/                     optional supporting files
  licenses/                   applicable notices
```

```json
{
  "format": 1,
  "id": "org.example.integration",
  "name": "Integration example",
  "version": "1.0.0",
  "target": "minpocket-aarch64-musl-v1",
  "kind": "ui",
  "entry": {"path": "app"},
  "requires": {"base": 1, "minpocket-sdk": 1},
  "background": true,
  "restart": "on-failure",
  "color": "#414868",
  "integration": {
    "display": "minpocket-v1", "audio": "minpocket-v1",
    "tray": true, "events": true, "watch": true,
    "schedule": true, "library_read": true, "background_audio": false
  }
}
```

Use `kind: "service"`, remove display integration, and add `entry.args: ["--service"]`
for the integration example's headless mode. Ordinary CLI/service executables need
neither the SDK nor heartbeat messages. GUI apps must poll their SDK connection.
Apps use normal Linux filesystem access as UID/GID 2000. They share that account;
this is not a general untrusted-code sandbox. Code and runtime files remain root-owned.

Place distributables under Data `Apps/`, then explicitly install through the
root administrative interface. Copying a ZIP alone does not install it yet.
Developers can create ZIPs with standard tools; no proprietary packager is required.
All discovery, installation, runtime activation, and service setup follows the
second confirmed display refresh. The app switcher lists open GUIs only.

## Complete legacy capability mapping

These names document migration, not supported compatibility aliases. Only the
`mp_client_*` interface is public. The shared library retains the internal wire
protocol; applications do not include its private packet or surface structures.

| Previous client capability | Shared SDK equivalent |
|---|---|
| GUI initialization | `mp_client_open(0)` |
| Integrated service initialization | `mp_client_open(1)` |
| Cleanup and disconnection | `mp_client_close` |
| Heartbeats, input, focus, lifecycle, acknowledgments | `mp_client_poll`, `mp_event` |
| Foreground state | `mp_client_focused` |
| Writable surface and acknowledged presentation | `mp_client_begin_frame`, `mp_client_present` |
| Return to launcher | `mp_client_home` |
| Progress indicator | `mp_client_progress` |
| Icon and progress indicator | `mp_client_tray` |
| Dynamic tray text | `mp_client_tray_text` |
| System toast | `mp_client_notify` |
| Stereo PCM submission | `mp_client_audio` |
| Subscribe/unsubscribe | `mp_client_subscribe`, `mp_client_unsubscribe` |
| App-owned event publication | `mp_client_publish` |
| File/directory watches | `mp_client_watch`, `mp_client_unwatch` |
| Cron and interval jobs | `mp_client_cron`, `mp_client_interval` |
| Scoped asynchronous file/directory access | `mp_client_open_file`, `mp_client_take_fd` |
| Monotonic clock | `mp_client_now_ms` |
| Auxiliary worker socket polling | `mp_client_wait`, followed by `mp_client_poll` |
| Direct pixels and Monogram text | Pixel pointer, `clear`, `rect`, `text`, `text_width` |

Python, Lua, and Rust expose the same service and drawing operations through the
shared C library. They add no separate session engine. ABI generation and SONAME
remain 1; SDK release 1.1 adds clock, progress, and auxiliary-descriptor waiting.

| Previous manifest capability | JSON `.app` field |
|---|---|
| Identity, display name, version | `id`, `name`, `version` |
| Architecture and protocol | `target`, `format`, runtime ABI declarations |
| Entry executable | `entry.path`, optional `args`, `cwd`, `interpreter` |
| UI, headless, emulator | `kind` and `integration.display` |
| Background execution | `background` |
| Crash restart | `restart: "on-failure"`, requires background |
| Fallback icon color/artwork | `color`, `icon` |
| Tray, events, audio, watches, schedule | Corresponding `integration` fields |
| Read-only brokered Library access | `integration.library_read` |
| Background audio approval | `integration.background_audio`, background and audio required |
| Interval/daily activation | `activation.interval_seconds` / `daily`, schedule required |
| Event activation | `activation.on_event`, events required |

The generated protected catalog is internal OS metadata. Apps do not distribute
`record` files or register arbitrary executables over IPC. First-party IDs are
reserved; the ordinary installer cannot impersonate ScreenScraper's worker access.

## Event, file, and scheduling limits

The public event fields are `type`, `serial`, `a`, `b`, `c`, and 64-byte `text`.
`MP_EVENT_RESULT` carries a=request/watch/job ID, b=`MP_COMMAND_*` command type, c=result.
`MP_EVENT_FILE` carries a=request ID, b=errno, and a received descriptor.
Consume it with `take_fd` before the next poll; unclaimed descriptors close.
Close consumed descriptors and use fsync when writes must survive power loss.

Use `MP_SCOPE_APP` for broker-owned `AppData/ID` and `MP_SCOPE_LIBRARY` for approved
read-only Library access. `MP_OPEN_READ`, `WRITE`, `APPEND`, and `LIST` select
regular-file or directory access. Paths permit spaces and UTF-8 up to 1023 bytes.
The broker rejects traversal, symlinks, nonregular files, and Library writes.
Normal `.app` HOME/XDG storage and ordinary Linux filesystem access remain available.

Apps can subscribe to four exact topics or trailing-`*` prefixes. They can publish
only their `APP_ID.*` namespace, up to 32 messages per second. Retained system events
replay with c=1. Topics include apps/storage readiness, app start/focus/exit,
battery/charging, and Wi-Fi state/connection. Applications cannot publish `system.*`.

Up to four nonrecursive watches observe immediate directory children or files.
Deletion/rename can require re-registration. Overflow, long names, and backpressure
produce an overflow notification; apps must reconcile their state. Watch events
use a=watch ID, b=inotify mask, text=changed basename.

Cron supports five fields, ranges, lists, steps, and normal restricted-day OR
semantics. It uses device local time and waits for a valid clock. Jobs run only
while powered on; they do not power on the device. Intervals are monotonic,
60–86400 seconds; missed intervals coalesce and restart after reboot. Zero seconds
cancels an interval; an empty cron expression cancels a cron job.

Each app can retain eight jobs, with 64 overall. Manifest interval/daily jobs use
IDs 254/255. A job starts its owner in the background and sends `MP_EVENT_TIMER`
with a=job ID. The job never steals focus. No schedule runs arbitrary privileged
commands. Cgroups, memory/I/O limits, watchdogs, focus, and recovery remain active.

## Building

```sh
make -C native/sdk CC=aarch64-buildroot-linux-musl-gcc OUT=/tmp/minpocket-sdk
aarch64-buildroot-linux-musl-gcc -O2 -Inative/sdk/include \
  native/sdk/examples/integration.c -L/tmp/minpocket-sdk -lminpocket -o app
# Put app and manifest.json in a directory, then ZIP its contents as Example.app.
```

The examples use synthetic artwork and no account credentials. Keep the SDK's
GPL-2.0-only notice and Monogram's CC0 notice with corresponding distribution files.


## Shared data themes and Clay documents

SDK 1.3.0-r1 and UI 1.15.2-r1 expose `minpocket-theme.h`, `minpocket-document.h` and the pinned `minpocket-clay.h`. Applications follow committed theme changes through `MP_EVENT_THEME`. They provide content/state/actions while the SDK owns the Clay arena/context, measurement, generic native painting and shared forms/dialogs. Do not embed `CLAY_IMPLEMENTATION` in an application. Custom drawing is appropriate for domain content such as artwork and controller diagrams. Independent font and icon choices remain separate from theme identity. See the SDK README and `examples/theme.c` for APIs, theme compilation, validation limits and the first/second-refresh boundary.


Launcher30FPS evaluation uses UI runtime1.19.4-r1. Exact vector alpha fills accelerate the shared CPU renderer without changing component APIs or Clay ownership. Root presentation pacing starts after the two boot refreshes; it does not change direct-emulator refresh. Static screens retain change-driven redraw. The renderer retains its existing source/scaled cache budgets.

The scene interpreter settles current Clay geometry before its single paint pass. Floating clips therefore use the current screen's parent dimensions, including the first return from a menu or a game list. Applications do not need a second private paint pass.

Root prepares a CPU lease worker after both boot refreshes. Launcher key presses and held direction repeats request a 1104MHz minimum for350ms, then the worker restores the previous minimum. Parent exit and handled termination signals also restore it. The worker preserves a higher minimum and does not overwrite an externally changed minimum. It sleeps without periodic polling when idle. This policy does not change the governor, maximum frequency or direct-emulator presentation. Launcher FPS alone does not establish battery savings.

The MP1 launcher now defaults to the shared UI1.20 GPU scene backend when its standalone graphics runtime is ready. Native bootstrap, text and unsupported scenes retain the existing CPU backend. See `sdk/SCENES.md` for the privileged DMA-BUF integration, failure semantics and separate runtime provisioning. The graphics runtime is an OS component and does not depend on a RetroArch `.app`.
