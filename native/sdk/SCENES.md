# Declarative screen themes

SDK 1.4 / UI 1.16 adds a data interpreter above the shared Clay document host.
Home, Apps and Settings expose semantic content models. Their placement, collection
item templates, visible component trees, local screens and directional focus rules
come from `layout.mpl`. A new layout does not require another launcher template.
The native renderer remains the drawing backend.

The supplied alternative layouts demonstrate different navigation models:

| Theme | Home | Settings | Apps |
|---|---|---|---|
| Midnight | One-game showcase and bottom dock | Category directory, then full-page controls | One large banner |
| Paper | Navigation index, game directory and details pane | Fixed text index and control sheet | Compact list |
| Amber | Three-column tile board and a separate local menu screen | Category tiles, then full-page controls | Two large launch tiles |

These are authored screen trees, not interpreter presets. Amber's local menu
uses `screen:amber-menu` and `back`; its buttons invoke allowlisted host actions.
Midnight and Amber condition category/control visibility on `settings.expanded`.
MinPocket Default retains the primary layout.

## Theme directory

Copy `native/themes/0.json`, use an unused ID from 4 through 15, then edit its
`screens`. Each screen has a `root` tree and an initial `focus` node identifier.
Identifiers must be unique throughout the file. Compile on your development host:

```sh
python3 production/theme-tool.py custom.json build/themes
```

Copy the resulting `build/themes/4/` directory to
`/media/Data/System/Themes/4/`. The directory contains `theme.json`, `theme.mpt`,
`layout.mpl` and optional `assets/*.mpa`. POSIX files must not permit group or other writes. FAT/exFAT Data files use the platform mount mask; the loader checks their filesystem type and owner instead. Other-write permission remains forbidden.
Select the theme in Settings > Appearance. Typeface and Icons remain independent.
Palette profiles are immutable once discovered until the launcher restarts. Layout
files reload after replacement, at the next polling/render opportunity. Use atomic
file replacement. Invalid replacement layouts retain the complete last valid tree.
A missing initial layout uses the native fallback. No executable theme scripts run.

An SDK application can load any compiled file with `mp_ui_scene_load()`. It can
select a screen using `mp_ui_scene_screen()`. For the system theme, request a screen
before calling `mp_ui_scene_sync()`. Do not request the initial screen every frame:
that would reset theme-authored local navigation.

## Minimal tree

```json
{
  "focus": "library",
  "root": {
    "type": "column", "id": "root", "padding": 24, "gap": 16,
    "children": [
      {"type": "text", "id": "heading", "text": "Library",
       "width": "grow", "height": 48, "font": 32},
      {"type": "collection", "id": "library", "bind": "home.games",
       "columns": 2, "rows": 3, "gap": 12, "scroll": "follow",
       "on": {"accept": "item.action"},
       "navigation": {"left": "menu"},
       "children": [
         {"type": "row", "id": "game", "gap": 12,
          "focus_background": "focus_bg",
          "children": [
            {"type": "image", "id": "cover", "bind": "item.image",
             "width": 96, "height": "grow", "fit": "contain"},
            {"type": "text", "id": "name", "bind": "item.title",
             "width": "grow", "height": "grow",
             "align_y": "center", "focus_color": "focus_text"}
          ]}
       ]},
      {"type": "button", "id": "menu", "text": "Settings",
       "height": 48, "width": "grow",
       "on": {"accept": "settings.open"},
       "navigation": {"right": "library"}}
    ]
  }
}
```

Place this screen object inside a complete version 1 profile's `screens.home`.
The file can contain additional named screens. `screen:<name>` opens one and
`back` restores the previous screen and focus. `focus:<node-id>` moves focus locally.
Host actions must belong to the host's allowlist; unknown actions have no effect.
Theme navigation cannot execute programs or bypass system input ownership.

## Components and placement

| Field | Meaning |
|---|---|
| `type` | `row`, `column`, `overlay`, `panel`, `spacer`, `text`, `image`, `icon`, `button`, `collection`, `setting`, `slider`, `switch`, `field`, `progress`, `component` |
| `id` | Unique ASCII identifier, 1–63 bytes |
| `width`, `height` | Integer logical pixels, `grow`, `fit`, or a percentage such as `45%` |
| `padding` | Integer or `[left,right,top,bottom]` |
| `gap` | Child spacing |
| `align_x`, `align_y` | `start`, `center`, `end` |
| `position`, `x`, `y` | Normal `flow` or viewport `absolute` positioning |
| `overlay` children | Floating children relative to their parent; file order controls stacking |
| `background`, `color` | Palette role, literal `#rrggbb`, or omitted transparency |
| `font`, `lines`, `text_align` | Text size, bounded line count and horizontal alignment |
| `radius`, `border`, `border_width`, `opacity` | Surface styling |
| `focus_background`, `focus_color` | Styling for the selected node or collection item |
| `focus_width`, `focus_height` | Expanded dimensions while a descendant has focus; fixed dimensions animate through the shared motion policy |
| `clip` | Clip descendants to this component |
| `visible`, `unless` | Conditional model binding; nonzero values mean true |
| `bind` | Semantic model value, `focus:<node-id>`, or `asset:<name>` |
| `fit` | Images: `cover`, `contain`, `stretch` |
| `fade_left`, `fade_right`, `fade_top`, `fade_bottom` | Image fade widths, as percentages |

Collections use `columns` (1–8), `rows` (1–12), `gap`, `scroll` (`page` or `follow`)
and optional `wrap`. Their children form an ordinary repeated component tree.
Within that tree, `item.*` bindings resolve with the collection source and item
index. Item templates inherit focus; interactive template leaves need `focus:false`.
Nested collections need separate sources instead of unbounded item nesting.

`navigation` accepts `up`, `down`, `left`, `right`. A target is another focusable
node, `auto` for spatial navigation, or `none` to stop. The object
`{"target":"menu","when":"always"}` overrides collection movement. The default
`when:"edge"` applies after movement reaches its edge. Disabled targets cannot
receive focus. `edit:true` collections emit `$edit.left` / `$edit.right`, which the
shared Settings adapter handles with the existing setting editor.

## System models and actions

| Screen | Sources and values | Host actions |
|---|---|---|
| `home` | `shell.navigation`, `shell.brand`, `home.games`, `home.consoles`, `home.selected.title`, `.metadata`, `.description`, `.image`, `.background`, `.video` (live preview frame), `.video.opacity` (0-255 fade, for `opacity_from`), `.background.opacity` (255 minus the video fade, so the fanart crossfades to the video), `.video.carousel` (games carousel opacity: 255, fading to 89 over 1.5 s while a video plays, 255 at once on a selection change), `home.video.button`, `home.video.action` (preview legend icons: R2, then play, or stop while the video plays), `home.video.hint.opacity` (legend fade, 0-255: shows once the selected game's video is offered, before it plays; for `opacity_from`), `home.video.audio` (deprecated since themes 1.3.4 / T127: always the speaker icon; use `home.video.action`); `item.title`, `.metadata`, `.description`, `.image`, `.icon`, `.action` | `game.open`, `search.open`, `home.focus`, `library.open`, `favorites.open`, `collections.open`, `discovery.open`, `apps.open`, `settings.open` |
| `apps` | `apps.items`, `apps.empty`, `apps.confirm`, `apps.back`, `shell.brand`; `item.title`, `.image`, `.action` (pending-install cards follow the installed apps with `.action` `app.install` and no image) | `app.open`, `app.install`, `apps.close` |
| `settings` | `settings.categories`, `settings.rows`, `settings.hints`, `settings.brand`, `.title`, `.section`, `.section.icon`, `.expanded`, `.footer`, `.hints.enabled`; `item.title`, `.icon`, `.setting` | `$workspace.enter`, `$workspace.accept`, `$workspace.back`, `$edit.left`, `$edit.right`, `settings.close` |

Settings uses `mp_ui_workspace_scene_draw()` and `mp_ui_workspace_scene_key()`.
The `setting` leaf invokes `mp_ui_setting_paint()`, the same component used by the
native workspace. Choices, confirmations, information dialogs, sound previews,
SSH annotations, configured button glyphs and keyboard ownership retain their
shared implementation. Keep a named categories source and rows source when
rearranging a Settings workspace. Local screens may reference either source.

The tray, critical battery protection, power confirmation and input ownership
remain system-owned. Themes cannot remove these protections. Clock settings still
belong to System > Clock. A theme cannot make unavailable functionality executable.
Applications can expose their own bindings and allowlisted semantic actions using
`mp_ui_scene_model`. Existing application documents continue to work; new data-driven
application screens opt into this API. The interpreter does not automatically
rearrange application-private Clay declarations.

## Custom images

Use `"assets":{"wallpaper":"wallpaper.png"}` in the source JSON and bind an image
to `asset:wallpaper`. The development compiler needs Pillow only when converting
images. It rejects absolute paths, parent traversal, symlinks, oversized images
and excessive decoded memory. Runtime images use a checked CRC and RGBA data.
The SDK loads them lazily and retains at most 32 images and named icons / four MiB per scene.
Theme files cannot address arbitrary filesystem paths through image bindings.

## Runtime contract and limits

The compiler emits little-endian `MPSCENE1` data: version and theme identity,
screen/node/string counts, payload CRC, fixed screen and node records, then a
bounded string pool. The C loader independently validates the complete tree,
references, parent order, depth, action syntax, permissions, sizes and expansion.
Unknown fields fail compilation. Unknown binary versions fail loading.

Limits: 32 screens, 256 authored nodes, depth 24, 16 KiB strings, 128 KiB file and
2048 expanded Clay elements. Collection wrapper elements count toward this budget.
The scene, its model and borrowed values belong to one thread. Values and images
must remain valid through drawing. Custom domain painters receive clipped local
coordinates. Use shared SDK components rather than implementing replacement widgets.

Call `mp_ui_scene_tick()` with one monotonic time, then draw when changed. Include
`mp_ui_scene_wait()` in the event-loop deadline. Logical input uses
`mp_ui_scene_input()`. The host applies returned selection/value changes and
allowlisted actions. Platform input repeat and keyboard exclusivity remain shared
system policies. Handle style/theme/focus events and redraw as appropriate.

First-frame snapshots use the native cached path. The OS must not create scenes,
read graphs, load assets or allocate Clay arenas before its second confirmed
refresh. The late library publisher renders the selected theme's canonical Home
screen with this same interpreter and semantic model before the next boot. Its
settled snapshot includes the selected typeface, icons and button-hint policy;
the optional cache descriptor preserves the selected console's stable key.
Appearance commits trigger an asynchronous refresh even while Settings is open.
Normal shutdown waits briefly for pending cache work; critical battery shutdown
does not wait. Atomic publication and alternating verified slots retain the last
valid snapshot if generation fails or loses power.

The root launcher loads the same ordinary SDK/UI shared libraries after those
milestones. A small ABI bridge synchronizes styles and forwards model calls.
The cached pixels remain visible through settings and catalog initialization,
until the matching live scene completes its layout. No Default Home is drawn
during this handoff. Qualify boot
with firmware-entry-to-first-refresh measurements, not launcher restart timing.

Checks: `make check-scene check-scene-workspace check-document check-components
check-theme check-style check-keyboard-shared check-keyboard-session`.
`examples/scene.c` and `examples/scene.json` demonstrate a file-authored app.
`tests/scene-fixtures.py` proves a second layout and navigation graph with the same
interpreter binary. Malformed replacements preserve the previous scene.

## Theme resource packs

See [THEME-RESOURCES.md](THEME-RESOURCES.md) for bundled fonts, icon fonts, SVG/PNG
icons, semantic fallbacks, independent catalog selection and compilation.

## Model-selected images and system browsers (UI 1.18)

An image can bind to `asset-of:<model-binding>`. The model resolves that binding
and returns the theme asset name in `mp_ui_scene_value.text`. The SDK validates
that name and loads `assets/<name>.mpa`; model strings cannot supply filesystem
paths. For example, `asset-of:library.system.logo` selects the current console logo.
The same mechanism supports application-defined collections and image categories.

The compiler permits 128 named images and 64 MiB of installed decoded image data.
Each individual image must fit 4 MiB. The runtime keeps at most 32 cached images
and 8 MiB of resident decoded data per scene. It evicts the least recently used
image only when the current frame does not reference it. A frame exceeding the
resident budget omits unavailable images, rather than invalidating paint pointers.

Home additionally exposes `library.systems` and `library.games` collections.
Only launchable catalog records contribute to console counts. The latter contains
games from the selected console. Its `item.*` bindings retain existing game
semantics, and `library.game.title`, `.metadata`, `.description`, `.image` and
`.background` describe the selected filtered game. `library.system.title`, `.count`
and `.logo` describe the selected console. `.art`, `.art.previous2`, `.art.previous`,
`.art.next` and `.art.next2` return asset names for the selected console and its
neighbors. Console asset keys use `system-<platform>-art` and `system-<platform>-logo`.
The console and filtered game selections survive local screen navigation.
`screen:games` enters a theme-authored game screen; `back` returns to console Home.

A theme controls all geometry and navigation. These bindings do not impose a
specific launcher template or modify MinPocket Default.

## Animated horizontal carousel (UI 1.19)

`type: "carousel"` uses the same count, selection, item bindings, actions and
navigation rules as a collection. It lays out repeated item templates horizontally
through Clay. It requires fixed viewport dimensions. Theme fields specify
`item_width`, `item_height`, `item_spacing` (center-to-center pixels), and
`transition_ms` (0–1000; default 250). Item sizes are bounded by 1920×1440.
The compiler and runtime reject configurations exceeding 16 simultaneously visible
item templates. Carousel nodes do not accept `font`, `gap`, `focus_width`,
`focus_height`, `columns` or `rows`; their type-specific fields replace those
inapplicable settings. Other node kinds retain their previous serialized bytes.

The selected item centers in the viewport. With `wrap: true`, neighboring templates
wrap around the collection. A single item renders once. Empty models use `empty`.
Selection changes animate artwork positions with cubic ease-out. Rapid or reversed
input retargets from the current visible position without locking navigation.
Accept and Back remain active during motion. Animations Off and Reduced motion
snap directly to the selected item. Hidden carousels settle before returning.

Call `mp_ui_scene_tick(scene, now_ms, animate)` from the host event loop and honor
`mp_ui_scene_wait()` when choosing the next wake-up. Model changes discovered during
draw also schedule motion. See `examples/carousel.json` and `tests/carousel.c` for
an application-owned model, animated frame checks and navigation examples.

After a blocking input wait, tick with the new event time before calling
`mp_ui_scene_input()`. Starting motion with the last idle frame's timestamp
can otherwise finish the transition before its first draw. The supplied scene
example refreshes the clock after input wakes the event loop.

UI 1.19.1 renders opaque rotated scenes in cached RAM before copying complete
columns to the framebuffer. This avoids expensive alpha-blend reads from uncached
DRM scanout memory. The buffer allocates lazily during draw, never during scene
creation or native boot frames. It uses width×height×4 bytes (2,764,800 bytes at
960×720), bounded at 16 MiB per scene. Transparent scenes and unsupported strides
retain direct rendering. Allocation failure also retains direct rendering.
Image scaling calculates coordinate maps once per draw instead of dividing for
every output pixel. Normal and rotated rendering retain identical pixels.

UI 1.19.2 also retains scaled RGB/alpha data for immutable loader-owned RGBA
assets. The 8 MiB per-scene LRU cache supports opaque span copies and skips fully
transparent spans. Model-owned mutable images remain uncached. Cropping and size
changes invalidate the scaled image. Source eviction or layout replacement frees
its scaled buffers. Opacity and edge fades retain ordinary sampling.


### Presentation and pixel work

The OS launcher presents its animated interface at30FPS on the saved60/120Hz panel mode. It renders into the existing back buffer, stages early completion without blocking input, and queues the buffer for every second60Hz refresh (every fourth120Hz refresh). Static screens retain event-driven redraw. SDK application timing remains host-controlled; direct emulators retain their independent presentation path. The first two boot refreshes bypass this policy.

UI runtime1.19.4-r1 uses exact AArch64 vector spans for rectangular alpha fills, with scalar fallback and identical rounding. Asset CRC validation uses a byte lookup table. Immutable scaled-image preparation computes shared vertical sample coordinates once. That release used4MiB source and8MiB scaled caches; UI1.22.3 increases only the source cache to8MiB. Clay still owns layout; these changes affect the existing drawing backend only.

The scene renderer performs a geometry-only Clay pass before its paint pass. This settles inherited floating clips after screen changes. A scene paints once per frame, so callers do not need private double-draw workarounds. The scene-return check compares the first returned Home frame with its full reference after differently sized menus.

## MP1 GPU composition (introduced in UI 1.20.0-r1)

The following describes the initial release. UI 1.21 extends command support and
cache limits as described in the next section.

The shared Clay scene interpreter automatically offers eligible image/panel scenes to the MP1 compositor. The native raster backend retains text, unsupported commands and worker-unavailable rendering. This preserves theme layout/navigation semantics and the native bootstrap. It does not enable GPU rendering for every command or remove CPU fallback.

A privileged DRM canvas provider calls `mp_ui_scene_dma_target(fd, framebuffer, pitch)` before drawing its current back buffer. The SDK duplicates the DMA-BUF descriptor with close-on-exec; the caller retains ownership. The MP1 surface is portrait XRGB8888,720×960,pitch2880, presented through the existing landscape960×720 negative-stride canvas. Ordinary applications should use the normal SDK canvas API; they do not connect to the privileged graphics socket.

Root starts `native/graphics/service.c` only after both confirmed boot refreshes. The separate `minpocket-graphics`1.0.0-r1 runtime owns its qualified Mali/glibc closure and worker; RetroArch installation is not required. Build it with `production/build-graphics.sh` and install the resulting sidecar using the existing privileged `appctl runtime` command. Provision this runtime in application storage when preparing an image. Keep it outside the first-frame FIT and the reserved8MiB late-tools slot. Missing graphics files retain CPU rendering.

The worker accepts only its Root parent's local peer credentials, bounds commands and imported images, and keeps an8MiB texture budget. Cached textures use immutable asset path/content identities, not allocator addresses. The SDK bounds IPC waits. On uncertain completion it kills the worker and waits for confirmed process exit before CPU reuse of the target; if exit cannot be confirmed, it terminates the privileged consumer rather than risk concurrent CPU/GPU writes. Root's supervisor then recovers the consumer. A worker restart clears imported targets and textures. No periodic GPU work occurs while idle.

GPU initialization and optional scene acceleration must not move before the second refresh. Root keeps its30FPS presentation policy; direct emulator presentation remains separate. Performance qualification uses confirmed DRM sequence/timestamp records and distinguishes moving generations from static buffer-settling updates. Loading an SDK GPU library alone is not evidence that frames used GPU composition.

## Animated shelves and measured content (UI 1.21)

`type: "shelf"` is an interpreted horizontal collection. Its model contract is the
same as `collection`: count, selection, item values and allowlisted actions.
`item_width`, `item_height` and `item_spacing` set pixel dimensions; `focus_percent`
sets selected-item growth (100–128, default 108). `transition_ms` sets the duration
(0–1000). The interpreter retains a bounded sixteen-item window, animates from the
current position when repeated input retargets the shelf, and stops scheduling
frames when all motion settles. Empty sources and disabled motion remain valid.
The theme owns directional navigation. See `examples/shelf.json`.

A `column` with `scroll: "focus-start"` follows the focused direct child. Its
`transition_ms` controls the movement. This allows a details-and-games stack to
scroll to another shelf without a screen-specific layout branch. Model data never
chooses coordinates.

Text supports `height: "fit"` with bounded wrapping. `anchor: "last-line"` reserves
one line in document flow and extends extra lines upward. `overflow: "sentence"`
uses the shared sentence ellipsis; `overflow: "clip"` clips without ellipsis.
`reserve_lines: true` on fit-height, start-anchored text keeps the height of all
`lines` lines when the value is shorter or empty, so the layout below it stays fixed.
`anchor_y: "bottom"` attaches a floating child to its parent's bottom edge.
A `collection` with `fit_rows: true` (UI 1.28.0-r3) is a vertical scrolling list of fixed-height rows: its single item
template must have a fixed `height`. The list takes the height its siblings leave in the column (give it no fixed
height) and shows as many whole rows as fit, at most `rows`; the rows themselves never grow or shrink. The usual
layout is components above, the list, then a footer for status or error text: when the footer appears, rows leave
from the bottom of the list and the selection still scrolls into view (`scroll: "follow"`). The Settings workspace
uses this for `settings.footer` (T097); `examples/list-footer.json` shows the pattern on its own.
These behaviors use the same text measurement and glyph renderer as CPU drawing.

`opacity_from: "<binding>"` multiplies node opacity by a model number clamped to
0–255. Shelf templates expose `item.unselected` as the inverse focus-growth alpha,
`item.selected`, `item.focused`, and `item.has_image`. `background_opacity` affects
only a node's background, preserving independent child opacity. `layer` sets a
floating paint layer for a non-collection subtree. `border_when: "focused"` and
`border_position: "outside"` provide focus outlines without shrinking artwork.
All generated wrappers and border rectangles count toward the 2048-element limit.

Images support `fit: "cover-pixels"`, which matches integer scaled-cover sampling.
`mask: "curved"` uses the shared curved coverage mask. Its `fade_left` and
`fade_bottom` parameters control the ellipse and lower shading. CPU and GPU use
the same discrete coverage values. These features are generic scene properties;
MinPocket Default declares its layout in `native/themes/0.json`.

### Immutable model images and GPU composition

For a model image, set `value.detail` to a stable immutable content identity.
Changing pixels requires changing that identity. RGB words, RGBA words, indexed
images with a 256-entry RGB-word palette, and coverage masks retain their public
pixel formats. The GPU caches images, palettes and shared glyph coverage. Indexed
images upload directly; the shader applies their palette without a CPU RGBA
expansion. A frame pins its images until composition completes. Explicit eviction
keeps the client and worker caches consistent. The cache is bounded to 32 MiB
and 64 entries, with an 8 MiB per-image upload limit. Unsupported scenes retain
CPU rendering after the worker can no longer write the framebuffer.

UI 1.21 appends `image_fd` and `image_offset` to `mp_ui_scene_value`. Set
`MP_UI_SCENE_IMAGE_SOURCE` only for a borrowed, immutable regular file containing
contiguous pixel bytes at that offset. The descriptor, pixels, palette and identity
must remain valid throughout drawing. The source descriptor avoids a temporary
copy before driver upload; it does not provide end-to-end zero-copy rendering.
Offsets are bounded to 1 MiB. Strided images use the bounded conversion path.
CPU fallback continues to read `image.pixels`; supplying only a descriptor is not
valid. Applications using the appended fields must require UI 1.21 or later.
Earlier pinned UI runtime releases remain available to existing applications.

UI 1.24 adds `MP_UI_SCENE_IMAGE_LIVE` for images that change every frame, such
as video. Give each frame its own `detail` (for example a frame counter) and,
when the frame lives in shared memory, set `MP_UI_SCENE_IMAGE_SOURCE` with its
descriptor and offset. The GPU cache keeps only the newest frame of each live
node, so a video does not evict other artwork; scene preparation skips live
images.

UI 1.27 appends `image_dmabuf` (`mp_ui_scene_dmabuf`) to `mp_ui_scene_value`
and adds `MP_UI_SCENE_IMAGE_DMABUF` for a decoded NV12 video frame that stays in
the decoder's dmabuf, as `mp_media_video_latest_dmabuf` (SDK 1.12) returns it.
Set it together with `MP_UI_SCENE_IMAGE_LIVE`, a per-frame `detail` and
`image.width`/`image.height` equal to the frame size; `image.pixels` may be
NULL. The GPU compositor (graphics 1.3.0-r3 or later) imports the buffer as an
external texture with the frame's BT.601/BT.709 matrix and range: no RGA pass,
no upload, no CPU copy. It keeps the imports of the decoder's rotating buffers
(at most 16) and takes no texture-cache bytes for them. When the compositor
cannot import a frame (an older graphics runtime, an unusual layout), the scene
converts the frame on the CPU and uploads it from then on; the CPU renderer
converts it the same way. The descriptor is borrowed through drawing.
Applications using the appended field must require UI 1.27.0-r1 or later.

On MP1, Root prepares its compositor and performance lease only after both boot
refreshes. During interaction, the lease requests a 400 MHz GPU minimum and the
existing 1104 MHz CPU minimum. It restores the previous minima on idle, timeout,
parent exit or orderly termination, and preserves externally increased minima.
Idle scenes do not run a continuous animation timer. This clock policy is separate
from the theme file and applies to the shared rendering path.

`type: "preload"` optionally prepares nearby text without displaying another tree.
Its `bind` names a collection source; `columns` bounds directional lookahead to
1–8 items. Direct text children declare the eventual fixed width, fixed or content-fitting height, font,
wrapping and item binding. The GPU shares these glyphs with visible text that has
the same rendering properties. It observes selection direction without changing
selection. Preparation runs only within a short spare-frame budget and does not
schedule idle redraws. Missing content and CPU rendering safely ignore lookahead.
Applications should treat preparation as a performance hint, never a requirement
for correct display. A preload subtree cannot contain an interactive collection.

## Frame preparation and collection padding (UI 1.22)

Collections now honor their `clip` setting for item wrappers. Use `clip: false`
when a theme intentionally places a focus background outside an item's content
cell. This permits selection padding without clipping it to the text/icon height.
The primary sidebar defines a44px highlight around32px icons, and expands its
bottom-anchored collection height while focused. Closed rail geometry is retained.

Text lookahead uses an SDK-owned preparation worker with24 copied jobs.
Workers receive bounded text, rendering properties and dimensions, never model
callbacks or Clay contexts. Coverage uses the same native font renderer as visible
text. The queue discards stale style generations and joins safely on scene release.
Coverage storage is bounded to6MiB, with up to1MiB temporary RGB raster storage.
Workers sleep when the queue settles. Visible rendering remains correct when a
result is unavailable. This is an optimization, not a second rendering path.

A `preload` subtree may also contain fixed-size image nodes, such as
`{"type":"image","id":"nextBackground","bind":"item.background","width":960,"height":720}`.
A privileged display host can call `mp_ui_scene_prepare(scene, model, budget_ms)`
after it submits a complete frame to its display queue. The interpreter prepares
upcoming immutable images on the same GPU connection. It draws no pixels, changes
no selection and schedules no redraw. Model values remain borrowed for the call.
Call from the scene's owning thread. Ordinary applications without a privileged
DMA target receive a no-op result.

The work-start budget is capped to8ms and checked between uploads. A single driver
upload can exceed the remaining budget, so do not call before frame submission.
Existing bounded IPC recovery still applies. On MP1, Root waits until the deferred
flip actually enters KMS, then uses a2ms work-start budget in the spare presentation interval. Idle scene wakeups can also import prepared assets without scheduling another frame. No preparation
worker, GPU connection or Clay layout runs before the confirmed boot milestones.
Boot snapshot publication and catalog housekeeping wait until Home motion settles;
explicit normal shutdown snapshot preparation retains its existing bounded path.

The `examples/preload.json` scene demonstrates both text and image preparation. After submitting a visible frame, an application can call `mp_ui_scene_prepare(scene, &model, 8)` on its scene-owning thread. The hook imports ready glyph coverage and resolves borrowed image values only during that call. Skip the hook while submitting a deadline-critical visible frame. Text preparation uses the SDK-owned worker automatically; the application must continue to destroy the scene normally.

The GPU cache retains at most two recently used procedural curved masks. These masks remain inside the 64-entry/32MiB limits. Artwork changes and artwork-free games cannot evict these expensive reusable masks. A third shape releases the oldest retained shape for ordinary eviction. Connection recovery clears retained ownership with the rest of the cache.

The MP1 display backend exports each of its two launcher buffers once and borrows the retained CLOEXEC descriptors for later SDK submissions. It does not issue GETFB or create another GEM reference on every frame. The optional submission worker starts after the second confirmed refresh. A bounded in-flight refresh wait keeps discretionary work out of the next frame deadline; safety/input processing resumes within50ms if a queued refresh stalls. These display details do not change theme geometry or the public GPU command protocol.

For content-fitting visible text, use `height: "fit"` in its preload template too. The preparation worker computes the natural box and last-line extent with the shared text layout helper. The cache identity records content-fitting height semantically, so the prepared and visible glyphs share the same key. Fixed-height templates keep their explicit alignment behavior.

The glyph worker inherits the scene-owning thread priority. Native font access uses a shared lock; lowering only the preparation worker priority can delay visible rendering while that worker owns the lock. The worker still sleeps when no queued work exists and never draws or owns input.


UI1.22.1 and graphics1.1.1 reuse one size-sealed upload buffer for native glyphs, masks and generated images. The buffer has an8MiB address-space/file bound and allocates pages as written; sender and receiver share those pages. The GPU texture cache remains64 entries/32MiB. The owning UI thread writes only after the preceding upload acknowledgement. The worker retains one read-only mapping for that sealed file and consumes each upload before acknowledging it. Immutable file-backed model images keep the existing borrowed-descriptor path. A disconnect clears sender/receiver mappings after existing worker recovery establishes safe ownership.


## Complete theme lookahead (UI1.22.3)

Preload image children can resolve `asset-of:` bindings from the theme's own immutable images, as well as model images with stable content identities. Loader-owned images use the same path/CRC-based identity as visible rendering. Their pixels remain subject to the bounded8MiB loader budget and frame pinning. No library IDs or fixed item counts enter preparation. Use `wrap: true` on the preload node when its collection wraps; directional lookahead crosses the last/first boundary and skips the selected item.

The GPU now supports the shared document renderer's uniform rounded panel fills through cached integer-coverage masks. Colors and opacity remain draw uniforms, so list rows share coverage without theme-specific code or a new GPU protocol. Unsupported components retain CPU fallback. These masks share the existing64-entry/32MiB texture cache. Rounded borders still use the existing fallback.

Keep preload text dimensions and alignment identical to the visible element. Collection templates can produce fractional cells; include the integer bounds used by the renderer when necessary. Layout-specific preload templates belong in each theme file. Scene files remain responsible for their own focus and navigation rules.


UI1.22.3 raises the shared scene image working-set limit from4MiB to8MiB, retaining32 slots and the4MiB individual-image limit. This accommodates visible console artwork plus upcoming logos without repeated file decoding during animation. It does not warm an entire game library. GPU texture storage remains32MiB. Custom button/text/icon backgrounds follow the same native fill and clipping behavior as CPU rendering.

The MP1 interaction lease remains active while a direction button repeats, including static-list navigation. It releases after button release and settled motion. The existing350ms helper expiry and parent-exit restoration remain active; idle clocks and GPU autosuspend remain available. No higher clock floor is introduced.


## Graphics1.1.2 texture storage reuse

The compositor can recycle eight unreferenced texture allocations by dimensions and pixel format. Public asset keys still expire on eviction. Every reused allocation receives a complete `glTexSubImage2D` update, so no earlier pixels survive. Active plus recycled bytes stay within the existing32MiB cache ceiling; disconnect/restart destroys both sets. Qualified Mali/glibc libraries and the IPC command ABI remain unchanged.

Root retains its existing in-flight and idle preparation windows after the protected boot refreshes. The millisecond argument is a scheduling budget, not a hard interrupt deadline for an individual bounded texture upload. Actual DRM timestamps remain the timing evidence.
