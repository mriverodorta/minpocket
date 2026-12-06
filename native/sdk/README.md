# MinPocket graphical application SDK 1

The SDK connects independent ARM64 musl Linux applications to the existing MinPocket session manager. One shared `libminpocket.so.1` implements display, focused controller input, audio submission, tray indicators, and system integration. Python, Lua, and Rust bindings call that same C library. Applications do not link the launcher or embed a separate copy of its renderer.

The implementation supports graphical ZIP `.app` bundles through one managed execution path. It does not introduce X11, Wayland, a browser, GPU APIs, or a second compositor. Ordinary CLI/service bundles can continue without the SDK. SDL integration remains a separate adapter.

## Distribution and runtime requirements

A developer uses the matching AArch64 musl toolchain and the public header in `include/minpocket.h`. `libminpocket.so.1` has SONAME/ABI generation 1 and an opaque context. Internal session structures do not form part of its public C interface. Binary compatibility applies to this Linux/AArch64/musl target, not ordinary glibc desktop binaries.

The MinPocket library, bindings, and examples retain the project's **GPL-2.0-only** license. This is not a permissive-license SDK. Monogram artwork uses CC0. Python, Lua, libffi, zlib, and GCC runtime files retain their separate notices. The GCC runtime includes its runtime exception. The runtime packager preserves notices; public release still requires the repository's source/license qualification.

Runtime packs install separately into managed application storage. Apps pin exact installed releases and reuse their library/interpreter files. None of these runtimes enters the initial boot FIT or CPIO. Installation and activation follow the second confirmed display refresh. No interpreter process starts merely because its runtime is installed.

| Application | Required runtime ABI 1 declarations |
|---|---|
| C | `base`, `minpocket-sdk` |
| Python | `base`, `minpocket-sdk`, `python3.12` |
| Lua | `base`, `minpocket-sdk`, `minpocket-lua` |
| Rust example | `base`, `minpocket-sdk`, `compiler` |
| glibc program (vendor/prebuilt binary) | `base`, `glibc` (+ `minpocket-graphics` for GLES) |

`python3.12` pulls in `ffi` and `zlib`. `minpocket-lua` pulls in Lua 5.4 and the SDK. `compiler` supplies GCC's shared support library, not a compiler. Rust applications are compiled ahead of time; the device does not run Cargo or rustc. Python's initial pack includes ctypes and its qualified standard-library modules. SSL, sqlite, pip, venv, third-party wheels, and general desktop Python compatibility are not promised by this initial pack. Extension modules must match this Python build, architecture, and musl ABI. Lua modules must match Lua 5.4, not LuaJIT or Lua 5.1.

Apps are musl programs. A program that must be glibc (a prebuilt vendor binary, anything linked against ARM's
`libmali`) uses the OS's one shared glibc instead of shipping its own: declare `glibc: 1` and start it with
`/usr/lib/glibc/ld-linux-aarch64.so.1 --library-path "$MP_APP_ROOT/lib:/usr/lib/glibc" PROGRAM`. The runtime is
Debian bookworm glibc 2.36 with GCC 12 `libstdc++`/`libgcc_s`; build against that or older. Never put
`/usr/lib/glibc` in `LD_LIBRARY_PATH` (musl programs would search it). Details: `../GLIBC-RUNTIME.md`.

`production/pack-runtimes.py` builds the pinned runtime ZIPs. `production/package-sdk.py` exports headers, the shared library, bindings, neutral examples, notices, and the required client/font sources. It excludes firmware, private configuration, game assets, and research files. Bundles can use ordinary ZIP tools; the example packager only demonstrates that format.

## Graphical manifest

```json
{
  "format": 1,
  "id": "org.example.viewer",
  "name": "Viewer",
  "version": "1.0.0",
  "target": "minpocket-aarch64-musl-v1",
  "kind": "ui",
  "icon": "icon.mps",
  "entry": {"path": "app"},
  "requires": {"base": 1, "minpocket-sdk": 1},
  "background": true,
  "integration": {
    "display": "minpocket-v1",
    "audio": "minpocket-v1",
    "tray": true,
    "events": true
  }
}
```

Use `kind: "emulator"` for the existing single-executing-emulator policy. UI/emulator bundles require `display: "minpocket-v1"` and `minpocket-sdk: 1`. Headless bundles require no display. `sdl2-v1` is not implemented. Integration requests remain optional for ordinary CLI/services.

`tray`, `events`, `watch`, and `schedule` are explicit boolean integration permissions. `audio: "minpocket-v1"` permits PCM submission under the OS audio policy. `watch` and `schedule` enable the existing broker APIs; scheduling additionally requires `background: true`. Ordinary Linux filesystem operations and inotify do not require the file broker. Broker-owned app files retain the existing SDK's `AppData/ID` scope; normal `.app` user files use HOME/XDG directories instead. The SDK does not grant arbitrary root access.

Icons currently use prepared `.mps` artwork, up to 320×200 pixels. The installer copies the icon into the protected catalog. The Apps grid loads it after boot. Icons are not executable and never become display surfaces.

A Python entry adds `"interpreter": "python3.12:python3"`; a Lua entry adds `"interpreter": "lua5.4:lua"`. The runner resolves declared commands through pinned runtimes. It supplies `PYTHONHOME`, the SDK's `PYTHONPATH`, and Lua's module paths. An app that requires `gstreamer` gets `MP_GSTREAMER_ROOT`, `GST_PLUGIN_SYSTEM_PATH`, `GST_PLUGIN_SCANNER` and a `GST_REGISTRY` in its cache directory; use it through the [media API](#media-jpeg-screenshots-and-thumbnails). Apps do not hard-code runtime installation directories.

## Display and lifecycle

Call `mp_client_open(0)` for a GUI. It consumes the runner's inherited session socket and shared display descriptor. It fails outside a managed session. Call `mp_client_open(1)` for an integrated headless service. Session descriptors 3 and 4 remain reserved until initialization, including a small placeholder surface for headless clients. One context belongs to one application thread. Background workers must coordinate through that thread.

The surface is 960×720 logical pixels, row-major, with a 960-pixel stride. Each 32-bit pixel contains opaque `0x00RRGGBB`. The system status bar/switcher can overlay application pixels. Physical panel rotation stays with the OS.

1. Poll events with `mp_client_poll`, including while hidden.
2. Obtain a drawable buffer with `mp_client_begin_frame`.
3. Draw through the pixel pointer or the clipped clear, rectangle, and shared text helpers.
4. Submit with `mp_client_present`.
5. Wait for a frame acknowledgement before reusing shared storage.

The two surface buffers are shared memory that is mapped on the first write. The first present draws into a fresh buffer; from SDK 1.14.0-r2 the client then faults the other buffer in while it waits for the acknowledgement, so later frames start on resident memory.

### Presenting only what changed (SDK 1.14.0)

`mp_client_present_damage(c, rects, count, flags)` presents like `mp_client_present` and also says which rectangles
changed since the app's previous present (960x720 coordinates, up to `MP_PRESENT_MAX_RECTS`; more are merged into their
bounding box; `count` 0 means the whole frame). The system then copies only those rectangles to the screen instead of
the whole frame. With `MP_PRESENT_PORTRAIT` the buffer holds the frame already rotated for the panel (720 wide, 960
rows: pixel (x, y) at `[(959 - x) * 720 + y]`, what MinPocket UI 2 writes with `MP_UI_ORIENT_270`); the system then
copies rows and never rotates. Damage means "changed since my previous present", whichever of the two buffers it went
to: an app that double-buffers copies into the buffer it fills whatever changed since that buffer was last presented.
SDK modals draw landscape over the frame, so a portrait present while one is shown fails with `EINVAL`; while a modal
is shown or right after it closes, the whole frame is presented. Emulator apps always present whole landscape frames.
Requires SDK 1.14.0-r1 (`MINPOCKET_1_12`).

`begin_frame` returns NULL while hidden or while the previous frame awaits acknowledgement. Never retain a writable pointer across presentation or context destruction. Event polling sends the existing heartbeat. GUI apps must not block that thread with scraping, decoding, or lengthy work. Use worker threads/processes and return results to the UI thread. A failed GUI handshake, disconnected channel, or missing heartbeat returns control to Home. Applications close their context on normal exit.

Only the foreground GUI receives controller input. Double-tap M opens the system switcher; applications cannot capture that gesture. The switcher lists open GUIs, not closed apps or services. A hidden background-capable GUI can keep working. A GUI without background capability freezes. The emulator rule allows only one executing emulator; suspended instances can remain installed/open.

The session manager retains ownership of DRM, raw input, and sound devices. It applies cgroup limits, audio focus/mixing policy, lifecycle recovery, and watchdog supervision. Declaring audio support does not grant direct ALSA access or unrestricted background playback.

## Events and input

`mp_event` has fixed-width fields: type, serial, a, b, c, and a 64-byte NUL-terminated text field. ABI 1 uses 84 bytes. Poll returns 1 for an event, 0 for a timeout/interruption, or -1 for disconnection/error. Successful command submission does not imply successful service completion; inspect result events where applicable.

| Event | Fields |
|---|---|
| INPUT (4) | `a`: Linux event type; `b`: control code; `c`: value |
| FOCUS (5) | `a`: 1 foreground, 0 hidden |
| FRAME_DONE (6) | `serial`: acknowledged presentation |
| QUIT (9) | Close application resources |
| SYSTEM (18) | `text`: topic; `a`: integer value |
| TIMER (23) | `a`: scheduled job ID |
| FILE (25) | `a`: request ID; `b`: errno; consume descriptor with `take_fd` |
| RESULT (27) | `a`: request/watch/job ID; `b`: command type; `c`: result |

MP1 uses Linux key events (`a=1`), with press value 1 and release value 0. A/select is BTN_EAST (305), B/back is BTN_SOUTH (304). X/Y are BTN_NORTH/BTN_WEST (307/308). Directions use KEY_UP/DOWN/LEFT/RIGHT (103/108/105/106). Analog events retain their Linux absolute-axis codes and values. Global function-button events never enter the app stream.

PCM submission accepts exactly 480 stereo frames, interleaved signed 16-bit L/R samples at 48 kHz. Invalid block sizes fail. Submission is nonblocking; the app handles backpressure instead of busy-looping. No audio begins during boot through this SDK.

## Build and language examples

```sh
# From this repository, with the matching cross compiler:
make -C native/sdk CC=aarch64-buildroot-linux-musl-gcc OUT=/tmp/minpocket-sdk

# Against an exported developer SDK:
aarch64-buildroot-linux-musl-gcc -O2 -I"$SDK/include" \
  hello.c -L"$SDK/lib" -lminpocket -o app
```

Python uses ctypes from the qualified interpreter:

```python
from minpocket import App, FOCUS, QUIT
with App() as app:
    dirty = True
    while True:
        event = app.poll(250)
        if event and event.type == QUIT:
            break
        if event and event.type == FOCUS:
            dirty = True
        if dirty and app.begin_frame():
            app.clear(0x24283b)
            app.text(60, 100, 28, "Hello", 0x7dcfff)
            dirty = app.present() != 0
```

Lua uses the compiled Lua 5.4 module in `bindings/lua/`; it exposes the same operations as userdata methods. `local app <close> = require('minpocket').open(false)` closes resources automatically. `examples/hello.lua` shows the complete loop.

Rust uses the crate in `bindings/rust/`, without third-party dependencies. Set `MINPOCKET_LIB_DIR` to the exported SDK's `lib/` directory and use the matching musl linker. Dynamic linking to the SDK requires `-C target-feature=-crt-static` on the qualified musl target. The example additionally declares the `compiler` runtime for `libgcc_s.so.1`. `App` is neither Send nor Sync; a borrowed `Frame` prevents polling or presenting while a mutable pixel slice remains borrowed. The binding closes resources through Drop.

The C, Python, Lua, and Rust examples render the same neutral screen. They use B to return Home and support the global switcher. Their manifests and icons are synthetic. They need no game library or account credentials.

## SDK 1.1 additions and migration

Release 1.1.1-r1 retains SONAME and ABI generation 1. It adds `mp_client_wait`,
`mp_client_now_ms`, `mp_client_progress`, scope/mode constants, and matching
Python/Lua/Rust bindings. `wait` returns bit 1 for the session descriptor and bit
2 for the auxiliary descriptor. It caps its timeout at the heartbeat deadline;
call `poll` afterwards to service events and heartbeats. It does not consume the
auxiliary descriptor or transfer its ownership.

The former link-in `session/client.c` and `.pak` runner are removed. Applications
must use the public opaque context and normal JSON `.app` manifests. The private
wire transport now belongs to this shared library. See [APP-SDK.md](../APP-SDK.md)
for the complete capability mapping. `examples/integration.c` demonstrates scoped
files, watches, subscriptions, tray text, cron, and intervals; add `--service` to
its manifest arguments for a headless integration example. Matching manifests are provided as
`integration.manifest.json` and `service.manifest.json`; rename the selected file
to `manifest.json` at the ZIP root.

## Shared UI runtime

Opt in to `minpocket-ui: 1` to use the native list, drawer, context menu, and
confirmation dialog. See [Shared native UI runtime](UI.md) for the API and a
working `.app` example.

## System toasts

Toasts require MinPocket SDK runtime 1.1.2-r1 or later.

Use `mp_client_notify(client, MP_NOTIFICATION_INFO, "Copy complete", NULL)` for a
transient message from a graphical app or a managed background service. The
notification types are neutral, info, alert, warning, and error. A message accepts
up to 384 UTF-8 bytes. Pass a 32 × 32 row-major alpha mask for a custom icon or
`NULL` for the type's default. Python, Lua, and Rust expose the same operation
through `notify`. Their optional icon arguments accept a 1024-byte buffer or,
in Rust, a reference to a 1024-byte array.

The session shows three toasts at a time and queues up to eight total. Exact
duplicates from the same session coalesce, and a full queue drops new arrivals.
Queued toasts get their full duration once promoted. Short messages last two
seconds. Longer messages get more reading time, up to five seconds. The compositor
wraps text within 60% of the screen width and uses an ellipsis beyond six lines.
Toasts stack in the upper right, below the tray when visible, and do not take
controller focus. A successful SDK call indicates submission to the session.

## PocketKeys on-screen keyboard

PocketKeys provides controller-operated text entry through the shared MinPocket
UI library. Include `minpocket-keyboard.h` and link with `-lminpocket-ui`. The
managed app runner loads the library from system application storage.

Declare the UI ABI and minimum release in your `.app` manifest:

```json
"requires": {"base": 1, "minpocket-sdk": 1, "minpocket-ui": 1},
"runtime_minimums": {"minpocket-sdk": "1.1.4-r1", "minpocket-ui": "1.5.0-r1"}
```

Applications keep their existing display loop and call the keyboard API when a
text field needs input.

Call `mp_keyboard_create` when your UI needs text entry, then bind it once with
`mp_keyboard_attach(keyboard, client)`. Open a session with one or
more fields, an action label, and an accept callback. The callback owns validation
and application actions. Returning an error message leaves the editor open.

The SDK captures all controller input while the keyboard is open. Raw keyboard
buttons never reach the application's ordinary event handler. The SDK owns key
mapping, repeat and hold timing, clipboard requests/replies, and focus suspension.
It consumes closing-button releases before ordinary app input resumes. Global
session controls remain with the session manager.

Keep the ordinary `mp_client_poll`/`mp_client_wait` loop. Redraw the application's
clean base content on `MP_EVENT_MODAL`, just as on a focus change. This local
event reports invalidation and modal state, not a button. `mp_client_present`
paints PocketKeys automatically over that base frame. Do not forward buttons,
tick keyboard timers, calculate keyboard timeouts, or draw PocketKeys manually
for an attached keyboard. The accept callback supplies the completed values.
Call `mp_keyboard_destroy` before closing the client; both destruction orders
detach safely. Each client supports one attached modal keyboard.

The low-level input/timer/draw API remains available for standalone desktop
previews without an SDK client. Those integrations can use
`mp_keyboard_clipboard` and `mp_keyboard_paste` with their host clipboard.
`mp_keyboard_attached` distinguishes the managed path when a renderer also serves
a standalone preview. Forward the notice callback to `mp_client_notify` for
clipboard feedback. Managed clipboard serials use the high-bit request range;
ordinary application requests must leave that range to the shared runtime.

## Action dialog

Use `mp_ui_action_dialog_draw` from `minpocket-ui.h` to draw a centered panel
over the current frame. Route modal input through `mp_ui_action_dialog_key`
before the underlying screen handles it. A selects the primary action, X
selects the alternate action, and B closes the dialog. Supply NULL for any
action label to disable that key. Apps that use the dialog should require
MinPocket UI `1.3.0-r1` or later.

For optional background blur, call `mp_ui_action_dialog_draw_backdrop` with a
radius between 0 and 16 pixels. Zero leaves the background sharp. Draw a
fresh background before each call to avoid applying blur twice. The blur
option requires MinPocket UI `1.4.0-r1` or later.

## Task switcher

Use `mp_ui_task_switcher_draw` from `minpocket-ui.h` to draw the switcher modal
the OS uses for open applications: a centered panel with the selected task's
title centered at the top, one small icon per task with a focus frame on the
selected task, and button legends. The switcher `title` is shown only for a
selected task without a title. Supply each task's title and an optional icon (`MP_UI_ICON_XRGB`, or
`MP_UI_ICON_RGBA` with alpha in the low byte); a task without an icon shows its
initial. `MP_UI_ICON_ARGB` (`0xAARRGGBB`, the MPART3 app artwork layout) also
blends with the panel and requires MinPocket UI `1.23.0-r1`. Small icons are
enlarged by a whole factor so pixel art stays sharp. Icons with alpha are sized
by their visible pixels, so transparent padding does not make them smaller.
Route input through `mp_ui_task_switcher_key` while it is open: left/up and
right/down move with wraparound, A returns `MP_UI_TASK_SWITCH`, B returns
`MP_UI_TASK_BACK` and X returns `MP_UI_TASK_CLOSE` for tasks marked
`closable` when a close label is set. Draw the frame below the modal first,
optionally blurred. Clay places the panel and icon cells. See
`examples/task-switcher.c`. Requires MinPocket UI `1.23.0-r1` or later.

### Task manager: closing apps and background jobs (UI 1.25.0-r1)

`mp_ui_task_manager` wraps the switcher with one `mp_ui_task_detail` per task,
for a list of tasks that can be closing or running background work (the OS uses
it for M M). Each detail has an optional short `status` (`"45%"`, `"Closing..."`),
shown after the selected task's name in parentheses (`Scraper (45%)`; since UI 1.27.0-r2
no line is reserved under the icons), an `accept` label that replaces the switcher's for that
task (`"Open"` for a closed app with a running job, `""` to hide A while it is
closing), `can_stop` and `can_force`. Route keys through
`mp_ui_task_manager_key(manager, key, select_held)`: Y (`MP_UI_KEY_MENU`)
returns `MP_UI_TASK_STOP` when the selected task `can_stop` and a `stop` label
is set; X with SELECT held returns `MP_UI_TASK_FORCE` when it `can_force` and a
`force` label is set (and nothing else); other keys behave like the switcher.
Draw with `mp_ui_task_manager_draw`. Legends appear only when the selected task
allows them. Symbol node `MINPOCKET_UI_1_17`; see `examples/task-manager.c`.

## Charging screen (UI 1.29.0-r1)

`mp_ui_charging_screen_draw` draws a full-screen, input-free status screen for when the device cannot start yet,
such as a battery too low to boot or a power chip that does not answer (T131). It shows an animated pixel battery
with five segments, a title, an optional status line and an optional diagnostics line, centred with Clay. It uses
only the built-in pixel font and theme, so the OS also draws it before any storage is mounted.

```c
mp_ui_charging_screen screen = {.title = "Charging", .status = "3.45 V - charging - next check in 23 s",
                                .detail = "Power chip: responding", .level = 40, .charging = 1};
unsigned due = mp_ui_charging_screen_draw(&screen, &surface, NULL, now_ms); /* draw again in due ms */
```

- `level` 0-100 fills that many fifths; below 0 means unknown (empty).
- `charging` set: the segments above the level fill one by one every 450 ms. Unset: the battery blinks in the
  danger colour every 600 ms.
- The return value is the time until the picture changes; draw again then, or earlier when your text changes
  (a countdown). It returns 0 for invalid arguments and draws nothing.
- The screen takes no input. The caller decides when to leave it and what the buttons do.
- Monogram draws `·` high; use `-` or `/` as a separator.

Example: `examples/charging-screen.c`. Check: `make check-charging-screen`.

## Gallery: image grid and viewer (UI 1.28.0-r1)

`minpocket-gallery.h` (symbol node `MINPOCKET_UI_1_19`) provides the image grid and the full-screen viewer
that the Screenshots app uses. Apps supply images and captions; the components never read files.

- `mp_ui_gallery` draws a page of tiles (4 x 3 by default, at most 8 x 6) under an optional task heading
  and muted detail. The tiles are square and recessed, with shadow pixels. The selected tile is slightly enlarged,
  with a 3 px focus frame, and its caption turns from muted to pale. A scroll marker appears when the
  items do not fit one page. The legends sit bottom-right. A provider callback fills each visible tile with an
  `mp_ui_image` (XRGB pixels with a stride, `MP_UI_IMAGE_READY`, `MP_UI_IMAGE_LOADING` or `MP_UI_IMAGE_FAILED`) and a caption. Images are fitted into the tile with their aspect kept.
  With `count` 0, the grid shows the `empty_title` and `empty_message` instead.
- `mp_ui_gallery_key` moves through the grid and stops at the edges. Down into a short last row selects the last item.
  The function keeps `first` on a row that shows the selection. It returns `MP_UI_GALLERY_OPEN` (A),
  `MP_UI_GALLERY_DELETE` (X) or `MP_UI_GALLERY_BACK` (B). A key whose label is NULL is disabled.
  `mp_ui_gallery_visible` reports which items are drawn, so you can decode those first.
  `mp_ui_gallery_tile_bounds` gives a tile's image area, the size to decode thumbnails at.
- `mp_ui_image_viewer` fits one image into the surface (1:1 for a 960 x 720 screenshot). It draws a caption strip
  on top and a strip at the bottom with the position and the legends. Both strips are Storm at the approved 176/255 alpha.
  While `image` is loading, it shows the enlarged `preview`, such as the thumbnail. Left and Right return
  `MP_UI_GALLERY_MOVED` with the new `index` and stop at the ends. Y hides or shows the strips and returns
  `MP_UI_GALLERY_CHANGED`. X and B work as in the grid.
- Ask before deleting with the shared action dialog (`mp_ui_action_dialog`). Confirm and back follow the
  system A/B setting through `mp_ui_input`.

Clay (`mp_ui_layout_arrange` and `mp_ui_collection_bounds`) places the page and the tiles. The native renderer
draws Monogram text and the theme colors. See `examples/gallery.c`, which uses synthetic images and
optionally decodes a JPEG argument. `make check-gallery` covers navigation, paging, geometry, drawing, padded
strides, the empty state, the legends and the viewer.

## Background jobs for app workers (SDK 1.10.0)

An app that declares `"worker"` in its manifest gets a worker process (fd 3 in
the worker, fd 5 in the app). With no job active it stops with the app. Include
`minpocket-worker.h` in the worker and call `mp_worker_job_begin(label,
percent, icon)` when long work starts: the worker moves to a job cgroup of its
own, the status bar shows the job, and the user can close the app (X in the task
manager) while the job continues. Report with `mp_worker_job_progress` and
finish with `mp_worker_job_end`. Poll `mp_worker_job_fd()` and call
`mp_worker_job_poll()` when it is readable; 1 means the user pressed Y (stop
job): cancel, then end the job. While the job runs, the task manager keeps an
entry for the app; A reopens it, and the new app process receives the same
worker channel on fd 5, so ask the worker for its current state at start. When
the app quits while a job runs, do not tell the worker to quit. After the job
ends with the app closed, the system closes the channel and the worker should
exit on hang-up. Do the work in threads; child processes stay in the app cgroup.
Percent is 0..100 or `MP_WORKER_JOB_BUSY`; icons are `MP_WORKER_JOB_TASK`,
`MP_WORKER_JOB_DOWNLOAD` and `MP_WORKER_JOB_WARNING`. All calls return -1 on a
system without job channels. Symbol node `MINPOCKET_1_8`; see
`examples/worker-job.c`.

## Media: JPEG screenshots and thumbnails

SDK 1.8.0 (`minpocket-media.h`, symbol node `MINPOCKET_1_6`) writes JPEG files
through the GStreamer store runtime. Declare `"requires": {"base": 1,
"gstreamer": 1}`; the runner then provides the runtime (see the graphical
manifest notes above). Pass XRGB8888 pixels as an `mp_media_image` (stride in
pixels, optional clockwise `rotation` of 90, 180 or 270) and an optional
`mp_media_jpeg` with an output size and quality: a zero size keeps the
(rotated) source size, so the same call writes a full screenshot or a
thumbnail. `mp_media_jpeg_start` copies the pixels and returns at once; poll
`mp_media_job_wait(&job, 0)` from the frame loop (hosts that reap every child
call `mp_media_job_reaped`). `mp_media_write_jpeg` is the blocking form.

Each job runs in a child process. It uses the hardware path first (RGA scale
and rotation, then the VEPU JPEG encoder) and falls back to the CPU encoder in
the same job, reporting `MP_MEDIA_HARDWARE` or `MP_MEDIA_SOFTWARE`. The file
appears only when complete (written as `PATH.part`, then renamed). The calling
process never loads GStreamer, and applications never build pipelines or open
`/dev/videoN`. Declaring `gstreamer` also gives the app the OS media
group, which owns the RGA, VPU and JPEG encoder nodes; other apps cannot open
them (and still get the CPU path if they run the pipelines some other way). Measured on MP1 for a 960 x 720 frame: about 110-130 ms per
one-shot job in hardware (38 KB at the default quality), about 90-120 ms on the
CPU at quality 90 (197 KB); about 50 ms of either is pipeline startup. The OS
uses the same call for its screenshot key (M + R1). See `examples/media.c`.

SDK 1.11.0 (symbol node `MINPOCKET_1_9`) adds `mp_media_jpeg_start_dmabuf` for
pixels that are already in a dmabuf, such as a scanout buffer exported with
`drmPrimeHandleToFD`. Pass the descriptor, size, pitch in bytes and rotation in
an `mp_media_dmabuf`. The RGA reads the buffer itself and turns, scales and
converts it to NV12 before the call returns, so the caller can draw into the
buffer again at once; the CPU never reads the (usually uncached) source and the
job only encodes. The descriptor is borrowed. `ENODEV` means the RGA is missing
or cannot import that buffer: map it and use `mp_media_jpeg_start` instead (see
`examples/media.c`, which also shows the fallback). The OS screenshot key uses
this for both its own screen and a running game. Measured on MP1 for a 720 x 960
scanout buffer turned to 960 x 720: 7-9 ms in the caller (the CPU copy of the
uncached buffer took 32-34 ms); the hardware JPEG is written about 135 ms after
the call.

### Decoding still images (SDK 1.13.0)

SDK 1.13.0 (symbol node `MINPOCKET_1_11`) decodes JPEG files for galleries and viewers.
`mp_media_decode_start(path, &(mp_media_decode_options){max_width, max_height})` starts a job.
The job scales the image to fit inside the limits, keeps the aspect, never enlarges it, rounds
to even sizes and allows at most 4096 x 4096. Poll `mp_media_decode_wait(decode, 0)` from the frame loop. After
`MP_MEDIA_HARDWARE` or `MP_MEDIA_SOFTWARE`, `mp_media_decode_image` returns XRGB8888 pixels. The stride can be wider
than the image. The pixels stay valid until `mp_media_decode_close`, which also stops a running job.
Several jobs can run side by side. `mp_media_jpeg_size` reads the size from the header without the runtime.
The job decodes the JPEG on the CPU. The RGA (`v4l2convert`) then scales it and converts it to BGRx. If that fails,
the job uses the CPU path (`videoscale`, `videoconvert`). After one job needs the CPU path, later jobs in the
process start there. Set `MP_MEDIA_DECODE_CPU=1` to force the CPU path. The app needs the same
`gstreamer` runtime declaration as the JPEG writer. `make check-media-decode` runs the API against a fake
`gst-launch-1.0`. Decode times on the MP1 have not been measured yet.

## Media: video playback

SDK 1.9.0 (`minpocket-media.h`, symbol node `MINPOCKET_1_7`) plays local MP4 or
Matroska files with H.264 video and MP3 or AAC audio through the same
`gstreamer` runtime (declare it as for the JPEG writer). `mp_media_video_open`
starts a child process: the VPU decodes, the RGA scales to at most
`max_width` x `max_height` (default 960 x 720, aspect kept) and converts to
XRGB8888, and the audio track (with `audio` set) is decoded to 48 kHz stereo
S16. Set `loop` to restart at the end; a file that never produced a frame ends
instead of restarting.

Drive it from the frame loop: poll the descriptors from
`mp_media_video_descriptors` (they change after a loop restart), call
`mp_media_video_update` when one is readable (it never blocks), and draw
`mp_media_video_latest` when it returns `MP_MEDIA_VIDEO_FRAME`. The frame lives
in shared memory (`fd`, `offset`), so a scene can pass it as an image source;
its pixels stay valid until the next update. Pull PCM with
`mp_media_video_audio` (pass NULL to drop it); about one second is buffered.
Hosts that reap every child call `mp_media_video_reaped`. `mp_media_video_close`
stops the child. The process never loads GStreamer. Measured on MP1 (960 x 720,
H.264 + MP3): about 8% of one core for decoding and about 38% for the RGA
conversion with SDK 1.9. From SDK 1.11 the RGA imports the decoder's buffers
directly (`dmabuf-import`; the MP1 kernel's RGA driver was fixed for it), which
removes the CPU copy of every decoded frame; if a clip produces no frame that
way, the player runs it once more with the copying path. See `examples/video.c`.

SDK 1.12.0 (symbol node `MINPOCKET_1_10`) keeps the frames in the decoder's
memory: open with `mp_media_video_open_with(path, options,
MP_MEDIA_VIDEO_DMABUF)` and read each frame with
`mp_media_video_latest_dmabuf` (an NV12 dmabuf: descriptor, plane offsets and
pitches, BT.601/BT.709 matrix and range). There is no RGA pass and no copy;
`max_width`/`max_height` do not apply. A scene shows the frame with
`MP_UI_SCENE_IMAGE_DMABUF` (UI 1.27, see `SCENES.md`); the OS compositor samples
it in place. The mode needs GStreamer runtime 1.28.9-r7 or later (its
`libexec/minpocket-video-frames` helper hands the decoder's buffers over). With
an older runtime, or when a file gives no dmabuf frame, the player plays through
the RGA path and `mp_media_video_latest_dmabuf` fails, so always fall back to
`mp_media_video_latest` (`examples/video.c --dmabuf`). The descriptor stays open
until a newer frame arrives; the helper keeps the last four frames referenced,
so the decoder does not write into a frame that may still be on screen.

## File and folder picker

Include `minpocket-picker.h` and link `libminpocket-ui.so.1`. Declare
`"minpocket-ui": 1` in `requires` and `"minpocket-ui": "1.2.0-r1"` in
`runtime_minimums`. The picker opens on SD1 Data. Press SEL for Places and
choose SD2 to browse its mounted volumes. Use A to open folders or select a file.
Use Start to select the current folder in folder mode. B goes up one level or
cancels at the storage root.

Create a picker with `mp_ui_picker_open` when the user requests one. Set the
mode to file or folder and the access to read or write. While it is open,
route controller events to `mp_ui_picker_input` and draw it after the app
content with `mp_ui_picker_draw`. On selection, copy the returned path or take
the open file descriptor before closing the picker. A write file selection
opens an existing file without truncating it. To create a file, select a
writable folder and create the file relative to its descriptor.

SD1 system partitions are outside the picker. SD2 supports writes on
writable media. The picker reports write protection and preserves normal
filesystem permissions.

## System services

The following interfaces require MinPocket SDK 1.1.3-r1 and a launcher that
supports system requests. A current MP1 application uses:

```json
"requires": {"base": 1, "minpocket-sdk": 1},
"runtime_minimums": {"minpocket-sdk": "1.1.3-r1"}
```

Call `mp_client_system_request` with an operation, a request ID, an integer
argument, and up to 1024 bytes of data. The client receives
`MP_EVENT_SYSTEM_REPLY` with the same ID in `serial`, a positive errno or
zero in `a`, the operation in `b`, and the data size in `c`.
Call `mp_client_system_data` before polling the next event. Python, Lua, and
Rust expose the same requests and replies.

| Request | Argument and data | Result |
|---|---|---|
| Clipboard get | None | UTF-8 text bytes, without a terminator |
| Clipboard set | Text bytes, without NUL | Empty text clears the session clipboard |
| Storage list | None | Newline-delimited status. First line is `sd2 inserted` or `sd2 absent`. Subsequent lines give mounted path (`/media/Data`, `/media/Games`, SD2 volumes) and `ro` or `rw` |
| Storage mount | None | Discover and mount supported SD2 volumes read-write |
| Storage unmount | SD2 volume ID, without a terminator | Unmount that volume, or report `EBUSY` while an app uses it |
| Storage eject | None | Unmount all SD2 volumes. Remove the card only after success |
| Storage games writable | None | Foreground app only. Remount the games partition (`/media/Games`, and `Roms`/`Bios`/`Palettes` under `/media/Data`) read-write. It is read-only from boot. The system returns it to read-only once File Manager and File Transfers have both exited |
| Storage games read-only | None | Foreground app only. Remount the games partition read-only, or report `EBUSY` while a file is open for writing |
| Power watch | 1 to register, 0 to unregister | Power preparation and resume events |
| Power ACK | Token from the preparation event's `serial` | Release this app's delay |
| Log | One message, at most 255 bytes | Add a timestamped, app-attributed record |
| Network status | None | One byte: offline (0), associated (1), or IPv4 default route present (2) |
| Network probe | TCP port and numeric IPv4 address as text | Reachability of that endpoint within three seconds |
| Secret get or delete | Key name followed by NUL | Read bytes or delete key |
| Secret set | Key name, NUL, then binary value | Atomically replace the app's value |
| Install request | Absolute path of a `.app` or `.runtime` under `/media/Data`, `/media/Games` or an SD2 volume, without a terminator | Foreground app only. The system opens its own review dialog (name, version, size, missing runtimes) over the app and replies after the decision: 0 installed, `ECANCELED` declined, `EEXIST` already installed, `ENOENT` missing runtime without an offline pack, `ENOSPC` not enough space, `EINVAL` unusable path or archive, `EBUSY` another review is open, `EIO` installation failed. Older launchers reply `ENOTSUP` |

Only the foreground app can read or write the clipboard or request storage
changes. The session keeps clipboard text in memory. Password and PIN fields
cannot copy to it. Apps use SD1 Data and mounted SD2 volumes. Raw SD devices remain root-only. An eject
request can unmount idle partitions before a busy partition causes failure.
Subscribe to `system.storage.changed` and query the current list after a change.

A power preparation event carries the action in `a` and a two-second deadline
interval in `b`. Save or release resources and acknowledge when ready. Later,
`MP_EVENT_POWER_RESUMED` indicates successful wake. File Transfers cancels a
running job and removes its staged item on shutdown when time permits. Sleep
resumes the same job.

Network status uses the Wi-Fi monitor and the kernel routing table. A route
does not guarantee internet access. The probe checks the requested TCP
endpoint only. It sends no application data and makes no automatic requests.
Apps can listen for `system.wifi.connected` and recheck on wake.

The system journal rotates two files under
`/var/lib/minpocket/applications/logs/system.log`. It records app lifecycle,
storage, Wi-Fi, and power events. Read it with `minpocket-sessionctl journal`.
App log writes are rate-limited.

Install requests (`MP_SYSTEM_INSTALL_REQUEST`, T046) are a header-only addition to the existing request call: no new
symbol, no ABI change. The system reads the archive with the application account's file permissions, so an app
cannot ask it to install a file the app itself could not read. The review dialog belongs to the system, not the
app: the app receives no input while it is open. Installation pins the archive's SHA-256 at review time and
refuses content that changed afterwards. Runtime packs that the archive needs and that sit in
`Data/System/RuntimePacks` are installed with it. Python and Lua expose `INSTALL_REQUEST`; Rust adds
`SystemOperation::InstallRequest`. See `examples/install-request.c`.

The secret store isolates keys by the authenticated installed app ID. Each app
can keep 32 keys. Key names use letters, digits, periods, dashes, or underscores
and fit in 47 bytes. Root owns the backing files. Values are not encrypted at
rest, and this does not add a sandbox between installed apps. Do not use it
to distribute developer credentials. Clear any client buffer that held a secret.

UI 1.6.0-r1 adds the shared Clay layout backend, component workspace and standalone
dialog APIs. Settings consumes that same component core. See [UI.md](UI.md#clay-components--ui-160-r1) and `examples/workspace.c`.


UI 1.7.0-r1 adds `mp_ui_workspace_draw_noted` for inline switch status and
nonselectable footer messages. It preserves ABI 1 and the existing component
structures. See UI.md and the workspace example.


UI 1.8.0-r1 adds shared system confirmation layout and directional repeat
preferences through `minpocket-controls.h`. Attached keyboards and shared menus
follow the profile automatically. Custom menu adapters can use its mapping,
repeat and prompt helpers without changing raw gameplay/diagnostic events.

UI 1.9.0-r1 adds `minpocket-keyboard-settings.h` for system keyboard shortcuts
and `minpocket-controllers.h` for the supported controller catalog. The attached
keyboard reads system bindings, maps input and draws matching legends/SEL help
without application forwarding. The named-page workspace draw API preserves
existing component structures. See UI.md and the workspace About example.

UI 1.9.1-r1 adds optional glyph values and picker choices through
`mp_ui_workspace_draw_glyphs`. It reuses controller legend masks and preserves
existing component structures and text-based rendering. See UI.md and the
workspace About example.

UI 1.10.0-r1 adds disabled switch and slider rows for explicitly planned
unavailable features. These rows keep Y Info but cannot change settings or emit
actions. Existing row structures and draw APIs remain compatible.

### Choice preview action (UI runtime 1.11.0-r1)

Supply `mp_ui_choice_action { action, label }` to opt into a Y action on a
choice dialog. The action event contains the highlighted choice value. It does
not accept, close, or change the dialog. A accepts and B cancels as before.
The borrowed label must contain 1–32 bytes and the action must be nonzero.
Pass the same optional context to input and drawing. A NULL or invalid context
retains the original behavior. Other dialog kinds ignore it. Held and released
Y events do not repeat the action.

Workspace APIs: `mp_ui_workspace_key_choice_action`,
`mp_ui_workspace_input_choice_action`, `mp_ui_workspace_draw_choice_action`.
Standalone APIs: `mp_ui_dialog_key_choice_action`,
`mp_ui_dialog_input_choice_action`, `mp_ui_dialog_draw_choice_action`.
The shared Clay footer draws Y with the supplied label, A Select, and B Cancel.
Confirmation glyphs follow the configured button layout. No existing structure
or function changes ABI. See `examples/workspace.c` for a noncommitting action.
Applications handle the returned action themselves, such as requesting audio
from their playback service. Drawing and key APIs do not produce audio.

### Standalone OS text entry (UI 1.12.0-r1)

Ordinary applications continue to use `mp_keyboard_attach`. OS/session hosts can
use `mp_keyboard_handle_event` to route SDK input events through the identical
physical mapping and configured shortcut implementation. It consumes active keyboard
input, ignores kernel repeats, and processes real press/release pairs. The host
owns modal capture, so the underlying screen receives no captured events.

`mp_keyboard_draw_strided` paints the same keyboard on a 960×720 surface with
explicit pixel strides. This supports rotated MP1 scanout without another private
keyboard implementation. Its scratch frame is allocated only for strided drawing,
then erased and freed when text entry closes. The original draw/attach APIs and
public structures remain compatible. See `examples/os-keyboard.c`.

### Shared appearance preferences (UI 1.13.0-r1)

Include `minpocket-appearance.h` and link `-lminpocket-ui`. Shared workspaces and
keyboard footers read the root-published `/run/minpocket-appearance` policy at
most every 250 ms. Missing or invalid policies preserve the last valid policy;
the initial default enables animations and button hints, with Normal motion.
The reader accepts a regular root-owned file without group/world write access.

`mp_ui_appearance()` returns `animations`, `reduced_motion` and `button_hints`.
`mp_ui_appearance_duration(milliseconds, spatial)` returns zero when animations
are off, or when a spatial transition meets Reduced motion. Non-spatial feedback
can remain animated in Reduced mode. `mp_ui_button_hints()` controls optional
menu legends. Explicit help and essential modal action labels remain available.
Applications with custom renderers should call these APIs for their own effects
and optional footers. See `examples/appearance.c`.

OS hosts call `mp_ui_appearance_configure(policy)` only after their initial
confirmed frames. This selects a thread-local explicit policy without filesystem
polling. Existing public structures and versioned exports retain their ABI.
Applications retain their pinned runtime until updated to this release; an older
runtime cannot implement these new appearance preferences automatically.


### Independent typeface and icons (SDK 1.2.0-r1, UI 1.14.0-r1)

Appearance stores Typeface and Icons separately. The default remains Monogram
with Pixelarticons. The bundled smooth faces are Inter, Roboto, Source Sans 3,
Noto Sans, and Be Vietnam Pro. Icon choices add Lucide, Material Symbols Rounded,
Phosphor, and Tabler. Brand artwork and application/game cover art do not change.
The horizontal three-slot battery retains the configured critical threshold and
charging animation in every icon family.

Include `minpocket-style.h` and link `-lminpocket`. `mp_style_get()` returns the
current `font`, `icons`, and monotonic `generation`. The SDK reads the root-owned
`/run/minpocket-style` file at most every 250 ms while the app is active. The file
format is `1 FONT ICONS\n`. Missing, malformed, unsafe, or unavailable assets
retain the previous effective selection. A graphical client receives the local
`MP_EVENT_STYLE` event when the generation changes. Repaint and discard cached
text measurements in response. No extra periodic wakeup is required. Headless
clients do not load the style assets.

The public `minpocket-font.h` APIs measure and draw using the same renderer as
`mp_client_text`, the shared Clay components, and the shared keyboard. Link the
SDK renderer once; do not compile another `font.c` into an app or UI library.
The smooth faces use proportional metrics and antialiased coverage. Always
measure text with `mp_font_width_px` or the Clay adapter. The drawing origin is
the capital top. Accents can extend above it. `mp_font_ink_bounds_px` gives the
actual vertical ink range. Existing `mp_font_glyph` retains Monogram bitmaps.
The implementation supports the existing UTF-8 path; complex-script shaping is
not introduced. Missing symbols fall back to Inter, then the existing Monogram
coverage. The glyph cache is mutex-protected and capped at 1 MiB per process.

Use `mp_style_icon(semantic_id, edge)` for 32px or 48px coverage masks. Treat
returned pointers as immutable. A NULL state glyph means that the host should
retain its existing colored pixel renderer. Existing shared 32px glyph arrays
use `mp_style_resolve_icon`; it preserves custom artwork. Do not place private
copies of theme selectors or widgets inside apps. See `examples/style.c`.

OS/test hosts may call `mp_style_configure(font, icons)` after their first and
second confirmed display refreshes. The call validates both selections before
changing either. Calling `(0,0)` disables policy reads without asset I/O or
allocation. Trusted assets install under `/usr/share/minpocket/fonts` and
`/usr/share/minpocket/icons`. Firmware ships the optional assets as the ordinary compressed `minpocket-style`
runtime, release `1.0.0-r1`. The existing runtime installer validates and expands
it after boot. A protected `/usr/share/minpocket` symlink points to that immutable
runtime release. Assets never enter the first-frame CPIO. Runtime packages and apps must declare the matching minimum
SDK/UI release; older pinned applications retain their previous renderer until
updated.

## Themes and shared Clay documents (SDK 1.3 / UI 1.15)

`minpocket-theme.h` exposes immutable theme profiles, semantic colors, bounded layout metrics and a generation counter. Applications normally follow the root-owned `/run/minpocket-theme` policy automatically. Handle `MP_EVENT_THEME` like `MP_EVENT_STYLE`: invalidate cached layout/artwork and redraw. Do not hardcode a palette or cache a theme structure across generations. Typeface and icon selection remain independent; only the explicit Settings action **Apply theme defaults** applies a profile's recommendations.

The supplied themes are MinPocket Default (shelves), Midnight (cinematic showcase and bottom dock), Paper (game directory and details pane) and Amber (tile board and separate menu screen). Their authored trees also provide different Apps and Settings arrangements. Default's palette is compiled into the SDK. Optional `.mpt` files load from `/usr/share/minpocket-themes`. The loader accepts version 1 fixed-size data, validates identity, CRC, bounds and file permissions, and retains the last valid profile on failure. Profiles contain no executable code. User applications cannot change the system policy. `mp_theme_configure()` is an explicit process-local override for OS tools, previews and tests.

`minpocket-document.h` and the pinned `minpocket-clay.h` provide a shared Clay document host. Link `-lminpocket-ui -lminpocket -pthread -lm`. Do **not** define `CLAY_IMPLEMENTATION` in applications. Create a document once, call begin, declare Clay content, then call end with an SDK canvas. The SDK owns Clay storage, text measurement, context switching, clipping, corners and ordinary command painting. Font/theme generation changes invalidate its measurement cache. Each document belongs to one thread; different documents can render from separate threads. Begin/end serialize Clay access, permit the shared layout adapter inside a document, and must execute on the same thread. Always end or destroy an active document before yielding control. Custom painters receive a clipped canvas and local bounds, and must respect its dimensions. Use them for content such as controller diagrams and artwork, not private replacement widgets.

Use `mp_ui_form_paint` for form rows, switches, fields, check/radio options, actions and progress. Use workspace/dialog components for settings, choices, information, confirmations and sliders. `mp_ui_home_arrange`, `mp_ui_collection_bounds` and `mp_ui_collection_move` provide shared Clay layout and navigation templates for collections. `mp_ui_panel_paint` provides the themed native drawing backend for panel surfaces. See `examples/theme.c` for an application document.

### Authoring declarative screens (SDK 1.4 / UI 1.16)

Theme JSON now includes named screen trees, ordinary collection item templates,
component placement and directional navigation rules. The shared SDK interprets
compiled `.mpl` files through Clay. Home, Apps and Settings expose semantic models;
new arrangements require theme files rather than launcher template changes.

Use `python3 production/theme-tool.py custom.json build/themes`, then copy the
resulting theme directory to `Data/System/Themes/<id>/`. See [SCENES.md](SCENES.md)
for the complete format, bindings, actions, limits, installation and SDK example.
Existing `.mpt` profiles remain compatible. Palette profiles load once per process;
layout files support transactional replacement. Invalid updates retain the last
valid scene. Existing application-private Clay trees require opt-in migration to
the scene model API; the interpreter does not automatically rewrite C layouts.

The first two display refreshes use the saved selected-theme scene. MPVIEW4 stores its pixels in native framebuffer order, removing scene recomposition from this path. MPVIEW1/2/3 snapshots remain readable. Input, style changes and library replacement invalidate the composite frame. The library publisher runs from the late tool bundle and remains available through `/sbin/minpocket-library`. Optional theme asset loading and Clay document allocation occur after both refreshes. Firmware timing must be checked with `/run/minpocket-boot-report`; application restart measurements cannot establish boot time.

UI runtime1.19.4-r1 settles current Clay geometry before its single paint pass, so floating clips do not retain parent dimensions from the preceding screen. Call the normal scene rendering API once; do not add a private second paint pass. Shared alpha-span optimization retains scalar pixel rounding and cache budgets. Root's30FPS presentation policy starts after boot milestones and does not change direct-emulator presentation.

Checks: `make check-theme check-document check-components check-keyboard-shared check-keyboard-session`. Native synthetic layout checks cover all four templates, independent fonts/icons, long text, rapid navigation and rotated canvases. First-party applications consume the same shared host and components as SDK applications.

Theme authors can bundle fonts and icon families. See
[THEME-RESOURCES.md](THEME-RESOURCES.md) for the resource schema and SDK catalog API.

### Primary Home components (UI 1.21)

The primary Home theme now uses the same interpreted Clay scene and GPU path as
other authored themes. UI 1.21 provides animated shelves, measured text anchors,
focus-following stacks, independently faded captions, outside focus outlines,
curved image coverage and bounded text lookahead. Theme JSON owns the layout and
navigation. See `SCENES.md` and `examples/shelf.json` / `examples/preload.json`.
Immutable model images support native indexed GPU uploads and optional borrowed
file descriptors. Applications using the extended image value must require
`minpocket-ui` release `1.21.0-r1` or later. Root uses the standalone graphics
runtime `1.1.1-r1`; existing pinned runtime releases remain intact.

UI1.22 adds bounded asynchronous text preparation and optional post-submission
image preparation for interpreted scenes. It also honors item clipping declared
by collection themes, allowing focus padding to extend outside a content cell.
See `SCENES.md` for host timing, ownership and budget semantics. Applications using
`mp_ui_scene_prepare` must require `minpocket-ui`1.22.0-r1 or later. The preparation
hook does not create an alternative layout or rendering backend.

UI1.22.1 pairs privileged MP1 GPU rendering with graphics1.1.1 and reuses a sealed shared upload buffer. The64-entry/32MiB texture cache remains bounded. Ordinary applications keep the same scene API and CPU fallback.

UI 1.26.0 (symbol node `MINPOCKET_UI_1_18`) adds `mp_ui_scene_draw_live` for
the frames in which the only model change is a new frame in a live image
(`MP_UI_SCENE_IMAGE_LIVE`, for example a playing video). It reuses the layout
and GPU command list of the last `mp_ui_scene_draw` and resolves only the live
images again, so no layout pass runs. The caller must know that nothing else
changed (selection, text, opacity, image size); the SDK itself refuses (-1) after
a theme, style, screen or revision change, while motion is pending, when a live
image is gone or when the last frame was not GPU-composed. Always keep the full
draw as the fallback (see `examples/scene.c`). Only the OS composes scenes on
the GPU today, so in an application the call returns -1 and costs nothing.
Measured on MP1 Home with a preview video: every video frame took the live path,
and the launcher's CPU time per frame fell from 15.2 to 11.0 ms.


### Durable shutdown checkpoints

Include `minpocket-checkpoint.h` and register `MP_SYSTEM_POWER_WATCH` after opening the shared client. On `MP_EVENT_POWER_PREPARE` with `MP_POWER_SHUTDOWN`, pause at an application-safe boundary. Commit the application-owned checkpoint durably, including file and parent-directory synchronization. Call `mp_client_power_checkpoint(client, request_id, event.serial, 0, opaque_hex_token)` only after the commit succeeds. Report a positive errno on failure. Root validates foreground ownership and the pending power serial. An error or missing emulator checkpoint cancels ordinary shutdown. Emergency battery shutdown retains its bounded grace period.

The opaque token contains 32–64 lowercase hexadecimal characters. Root stores the application ID, exact package version, content reference and token. It does not interpret checkpoint data or choose emulator cores. Root claims each record once before launch. A configured Back hold bypasses restoration. Unavailable or incompatible packages return to Home.

A resumed process receives `MP_APP_RESUME_TOKEN`. Validate application-owned format, package/content compatibility and checkpoint integrity before restoring. Call `mp_client_resume_ready(client, request_id, 0)` only after successful restoration and the first restored frame. Report an errno on failure. Root bounds startup and returns to Home on failure. A preparation image does not count as playable restoration.

On `MP_EVENT_POWER_RESUMED`, cancel the pending power transaction and resume normal input. Legacy empty power acknowledgements remain supported for ordinary applications and RAM sleep. Applications must not overwrite numbered user save slots to implement shutdown checkpoints.

Example: `examples/checkpoint.c` documents the callback contract. The native RetroArch package uses this same public helper and protocol.

Critical-battery shutdown does not create a new Root resume record or synchronize its startup marker. The OS retains its existing emergency deadline. An application may attempt its own checkpoint during that grace period, but it must not depend on a new automatic-resume record during emergency shutdown.

See [Optional startup capsules](STARTUP.md) for immutable dependency preparation, authenticated descriptor handoff and installed-file fallback.

## Optional executable modules

The [module request extension](MODULES.md) documents verified sealed descriptors,
bounded preparation, cancellation and the existing event-loop integration.
It remains under MP1 qualification and is not a published runtime guarantee.


## Optional authenticated runtime-image reader

SDK 1.7.0-r2 (2026-11-30) repackages 1.7.0 with no API or ABI change: the r1 release name had been used by two different builds of `libminpocket.so.1`. Declare 1.7.0-r2 as the minimum for anything added in 1.7.0.

SDK 1.7.0-r3 (2026-12-01) is the release the system image ships in `/usr/lib`. It changed a header only (no ABI change); the UI
library and first-party apps were rebuilt against it.

SDK 1.8.0-r1 (2026-12-03) adds the [media API](#media-jpeg-screenshots-and-thumbnails) under MINPOCKET_1_6 and ships with UI 1.23.0-r1 (task switcher). Declare 1.8.0-r1 as the minimum for `mp_media_*` and 1.23.0-r1 for the task switcher.

SDK 1.9.0-r1 (2026-12-03) adds [video playback](#media-video-playback) (`mp_media_video_*`) under MINPOCKET_1_7 and ships with UI 1.24.0-r1 (scene flag `MP_UI_SCENE_IMAGE_LIVE` for video frames). Declare 1.9.0-r1 as the minimum for `mp_media_video_*` and 1.24.0-r1 for the flag.

SDK 1.10.0-r1 (2026-12-03, T109) adds [background jobs for app workers](#background-jobs-for-app-workers-sdk-1100) (`mp_worker_job_*`) under MINPOCKET_1_8 and ships with UI 1.25.0-r1, which adds the [task manager](#task-manager-closing-apps-and-background-jobs-ui-1250-r1) (`mp_ui_task_manager_*`) under MINPOCKET_UI_1_17. Declare 1.10.0-r1 and 1.25.0-r1 as the minimums for them.

SDK 1.11.0-r1 (2026-12-03, T110) adds [dmabuf JPEG sources](#media-jpeg-screenshots-and-thumbnails) (`mp_media_jpeg_start_dmabuf`) under MINPOCKET_1_9 and plays video with the RGA importing the decoder's buffers. It ships with UI 1.26.0-r1, which adds `mp_ui_scene_draw_live` under MINPOCKET_UI_1_18. Declare 1.11.0-r1 and 1.26.0-r1 as the minimums for them.

SDK 1.12.0-r1 (2026-12-04, T113/T114) adds [dmabuf video frames](#media-video-playback) (`mp_media_video_open_with`, `mp_media_video_latest_dmabuf`) under MINPOCKET_1_10. It ships with UI 1.27.0-r1, which adds the scene flag `MP_UI_SCENE_IMAGE_DMABUF` and the appended `image_dmabuf` value field (no new symbols). Declare 1.12.0-r1 and 1.27.0-r1 as the minimums for them; the dmabuf mode also needs the GStreamer runtime 1.28.9-r7. UI 1.27.0-r2 (T118) shows a task manager status in parentheses after the task name instead of on a line under the icons; the panel is one line shorter (no API change).

UI 1.29.0-r1 (2026-12-06, T131) adds the [charging screen](#charging-screen-ui-1290-r1) (`mp_ui_charging_screen_draw`) under the new symbol node `MINPOCKET_UI_1_20`. Declare 1.29.0-r1 as the minimum for it. No existing symbol, structure or scene field changes.

UI 1.28.0-r4 (2026-12-05, T129) fixes settings sliders whose minimum is not zero: the track fills from the minimum, so the lowest value shows an empty track, and the slider dialog shows the same percentage as the row. Sliders that start at zero are unchanged. No API change.

SDK 1.14.0-r1 (2026-12-05, T124 phase 3) adds [damage-aware presents](#presenting-only-what-changed-sdk-1140) (`mp_client_present_damage`, `mp_present_rect`, `MP_PRESENT_PORTRAIT`) under MINPOCKET_1_12. The frame packet carries the rectangles and a portrait flag in fields older clients leave zero, so their frames stay whole landscape frames. UI stays 1.28.0-r3. Declare 1.14.0-r1 as the minimum for `mp_client_present_damage`.

SDK 1.14.0-r2 (2026-12-05, T124 phase 3) faults the second surface buffer in right after an app's first present, while the system shows that frame, so the first animation frame no longer pays about 3.5 ms of page faults for a fresh buffer on the MP1. No API change; apps need no new minimum.

SDK 1.13.0-r1 (2026-12-04, T107) adds [still-image decoding](#decoding-still-images-sdk-1130) (`mp_media_decode_*`, `mp_media_jpeg_size`) under MINPOCKET_1_11. It ships with UI 1.28.0-r1, which adds the [gallery components](#gallery-image-grid-and-viewer-ui-1280-r1) under MINPOCKET_UI_1_19. Declare 1.13.0-r1 and 1.28.0-r1 as the minimums for them. UI 1.28.0-r2 makes the image viewer's caption and legend strips nearly opaque so a screenshot's own text does not show through them (no API change). UI 1.28.0-r3 adds the [`fit_rows` scrolling list](SCENES.md) scene option for collections (fixed-height rows, as many as fit above a footer); layouts that use it need 1.28.0-r3 or later, older libraries reject them.

### ABI policy and check

Each SDK library keeps one soname major as long as its ABI stays compatible. The version scripts (`exports.map`,
`ui/exports.map`) list every exported symbol explicitly, generated from the recorded baselines in `abi/`. A change is
compatible when every recorded symbol is still exported in the same version node and new symbols use a new version node.
Anything else (a removed, renamed or moved symbol) is breaking and needs a new soname major. `make check-abi` builds both
libraries and compares them with the baselines (`abi.py check`); after a compatible addition, record the new baseline with
`abi.py dump` and regenerate the version script with `abi.py map`. The UI ABI includes Clay: the public `CLAY()` macros
call it from application code.

SDK 1.7.0 (minimum 1.7.0-r2) adds the [typed runtime-image capability reader](RUNTIME-IMAGES.md) under MINPOCKET_1_5. It distinguishes Root-published mounted objects from existing sealed startup capsules. The reader validates identities and secure descriptor-relative paths; the privileged producer remains responsible for image authority and lifetime. Existing capsule behavior and application launch remain unchanged until their separate producer/transport integration.
