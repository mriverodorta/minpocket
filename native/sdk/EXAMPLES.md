# Building the four example bundles

The source examples live in `examples/` and `bindings/rust/examples/hello.rs`. They use only synthetic colors, text, and icons. `package-examples.py` creates ordinary ZIP `.app` files after compilation. It is optional; any ZIP tool that preserves paths can create the same bundle.

1. Build the C example with `make -C native/sdk CC=YOUR_AARCH64_MUSL_CC OUT=OUTPUT`.
2. Build the Rust example with the matching musl linker, `MINPOCKET_LIB_DIR=SDK/lib`, and `RUSTFLAGS='-C target-feature=-crt-static'`.
3. Run `python3 native/sdk/package-examples.py --c OUTPUT/hello --rust RUST_OUTPUT/hello --output PACKAGES`.
4. Install the declared runtime packs once, then install each application archive through the existing administrative installer.
5. Open the example from Apps. Use B to return Home or double-tap M to switch among open GUIs.

Python and Lua examples use the device's shared interpreters. They do not need compilation on the packaging computer. Their interpreter and extension modules still need the qualified target runtime builds.

The examples intentionally avoid mandatory network accounts, ROMs, or proprietary assets. Their background capability permits continued event processing while hidden. Their static screens redraw on focus changes instead of running an unconditional animation loop.

## Shared Clay component workspace

`examples/workspace.c` uses the same public component implementation as Settings.
It supplies synthetic values and actions, with no screen-specific layout or
widget drawing. The example includes categories, switch and slider rows, a
five-option choice dialog, content-sized information and confirmed reset.
Build `workspace-example` with the SDK Makefile and package it with
`examples/workspace.manifest.json`. UI runtime 1.6.0-r1 is required. Values reset
when the example exits; it never changes actual device settings or storage.


## Task switcher modal

`examples/task-switcher.c` draws the same task switcher the OS shows for open
applications, with synthetic tasks: an RGBA icon, an XRGB icon and a task
without an icon. It routes one key through `mp_ui_task_switcher_key` and writes
the frame as PPM when given a path. Build `task-switcher-example` with the SDK
Makefile. UI runtime 1.23.0-r1 is required.

## Task manager and background jobs

`examples/task-manager.c` draws the task manager with a closing task that offers
SELECT+X and a closed app whose background job can be reopened (A) or stopped
(Y). Build `task-manager-example`; UI runtime 1.25.0-r1 is required.

`examples/worker-job.c` is a worker that runs a counted job: it begins a job,
reports progress, stops early when the user presses Y in the task manager and
exits when its app channel hangs up after the job. Build `worker-job-example`;
SDK 1.10.0 is required.

## Media JPEG writer

`examples/media.c` writes a full-size JPEG and a 320 x 240 thumbnail of a
generated frame with `mp_media_jpeg_start` / `mp_media_job_wait` and
`mp_media_write_jpeg`, and prints whether each used the hardware or the CPU
encoder. It then writes the frame from a dmabuf with
`mp_media_jpeg_start_dmabuf` (SDK 1.11.0; the dma-heap it allocates from is
open to root only) and shows the copying fallback for `ENODEV` or no buffer. Build `media-example` with the SDK Makefile; run it inside an app that
requires the `gstreamer` runtime, passing an output directory (default
`$XDG_DATA_HOME`). The component check `make check-media` runs the same calls
against a fake `gst-launch-1.0` (hardware path, CPU fallback with a rotated
source, failure, argument checks, dmabuf argument checks and `ENODEV`).

`examples/scene.c` shows the redraw pattern for live images: try
`mp_ui_scene_draw_live` when only a video frame changed and keep
`mp_ui_scene_draw` as the fallback (UI 1.26.0). `make check-scene-gpu-assets`
replays a live frame against a fake GPU compositor.

## Gallery

`examples/gallery.c` shows the gallery components from UI 1.28.0 with nine
synthetic images: the grid with its heading and legends, the full-screen
viewer, the shared delete confirmation, and the empty state after everything
has been deleted. Deleting removes only the in-memory item. With a JPEG path
as the argument, the first tile is decoded with `mp_media_decode_start`
(SDK 1.13.0; run it inside an app that requires the `gstreamer` runtime). Build
`gallery-example`. `make check-gallery` and `make check-media-decode` are the
component checks. The Screenshots app (`native/apps/gallery`) uses the same
calls.

## Video player

`examples/video.c` plays a local MP4 for a few seconds the way a frame loop
would: it polls the player's descriptors, updates, counts frames and pulls the
PCM, then prints the frame size and how much audio arrived, and can write the
last frame as a PPM image. Build `video-example` with the SDK Makefile; run it
inside an app that requires the `gstreamer` runtime:
`video-example /path/clip.mp4 5 last.ppm`. `make check-media` covers the player
against a fake `gst-launch-1.0` (caps parsing, double-buffered frames, PCM,
URI encoding, looping, a file without frames, argument checks).

## Durable power checkpoint contract

`examples/checkpoint.c` shows the shared power-event contract and application-owned commit callback. It uses `minpocket-checkpoint.h`; it does not implement an application state format or a private power protocol. Register `MP_SYSTEM_POWER_WATCH` first. The application must pause at a safe boundary, synchronize checkpoint files and directories, then acknowledge the pending serial with an opaque token. On resume, validate and restore before reporting the first restored frame through `mp_client_resume_ready`. These operations require a MinPocket Root build with the checkpoint protocol extension.
