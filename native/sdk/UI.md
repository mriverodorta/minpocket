# Shared native UI runtime

MinPocket UI ABI 1 uses the shared Clay layout backend and provides a multi-column list, drawer sheet, context menu,
and confirmation dialog. Release 1.1.0-r1 adds PocketKeys. Applications link `libminpocket-ui.so.1` and use
`minpocket-ui.h`. The library uses MinPocket's Monogram rasterizer and default
palette. Other processes can call the same C ABI from their language's FFI.

Declare both runtimes in a graphical `.app` manifest:

```json
"requires": {"base": 1, "minpocket-sdk": 1, "minpocket-ui": 1}
```

Full production images carry the runtime in late application storage. They
install it through the application platform after the second display refresh.
The first-frame launcher does not link it, and the initial initramfs excludes it.
Developers can also install the `minpocket-ui.runtime` archive on a compatible
device with the existing runtime installer. See the [PocketKeys API overview](README.md#pocketkeys-on-screen-keyboard).

SDK 1.1.4-r1 and UI 1.5.0-r1 add managed PocketKeys sessions. Bind with
`mp_keyboard_attach`; the shared SDK then captures keyboard buttons, owns timers
and clipboard replies, and paints the keyboard during presentation. Apps request
text and accept completed values. They redraw their clean content on the generic
`MP_EVENT_MODAL` event and do not map or forward keyboard buttons. Closing-button
releases stay captured. Existing application locks retain their prior runtimes
until those applications explicitly install a compatible update.

## List and overlays

- Supply fixed widths or flexible weights and alignment for each column. Rows
  expose text cells or tinted alpha-mask icons. Headers are optional.
- The row callback serves the visible rows during painting. Navigation queries
  additional rows as needed to skip disabled entries. Keep callbacks quick.
- D-pad movement reveals the focused row. The app owns item identity and marks.
  X emits a toggle result. Set the row flag to display the mark.
- Set the item count when your model changes. Restore focus by your own stable
  item identity if sorting or filtering changes its index.
- Open the left or right drawer with a list. It accepts the same row events as
  the main list. For a context menu, use the focused row bounds as its anchor.
- Route input to the overlay stack first. Only its top overlay receives input.
  Closing it reveals the previous overlay or the original list focus.
- Menus return an app-defined action ID and close. Confirmation dialogs return
  the action ID on accept or a cancellation result. Destructive confirmations
  start with Cancel focused. Left and Right change the focused button.
- A frame belongs to the app. Draw its content first, then call
  `mp_ui_overlay_draw` once before presentation. Redraw the content before
  drawing an overlay on a reused buffer. Keep provider data and labels valid
  for the lifetimes specified in the header.

The components render on ordinary SDK surfaces. The application supplies row
contents and actions. The native screen document is a separate design artifact.

## Build and try

```sh
make -C native/sdk CC=aarch64-buildroot-linux-musl-gcc OUT=/tmp/minpocket-sdk
mkdir -p /tmp/minpocket-widgets
cp native/sdk/examples/ui.manifest.json /tmp/minpocket-widgets/manifest.json
cp /tmp/minpocket-sdk/ui-example /tmp/minpocket-widgets/app
(cd /tmp/minpocket-widgets && zip /tmp/widgets.app manifest.json app)
```

Install `widgets.app` as a normal application. It exercises all four widgets
with in-memory items. It performs no file operations.

On a Linux host, use `make -C native/sdk OUT=/tmp/minpocket-sdk check-ui` to
exercise focus movement and restoration, disabled rows, viewport bounds and
rendering with a padded framebuffer stride.

### Picker fixture

The picker test opens the normal data paths. Run it in a disposable target
container. Create `/media/Data/Alpha`, `/media/Data/Denied`, and
`/media/SD2/Volume`. Create `sample.txt` under Data and `output.txt` under
Volume. Put the four bytes `data` in `output.txt`. Give UID 2000 ownership of
Data and the SD2 volume. Leave Denied owned by root with mode 0555. A fixture
may add a symlink in Data to verify it stays out of the selection list. Compile
`tests/picker.c` against the shared UI library and run it against this fixture.

## Clay components — UI 1.6.0-r1

The shared UI runtime now owns a bounded upstream Clay layout adapter. Lists,
drawers, menus, confirmation/action dialogs, picker panels, keyboard key rows,
and the new component workspace use this adapter. Native pixel drawing remains
the renderer. The SDK preserves ABI 1 and the existing entry points. Existing
installed apps retain their pinned runtime release until explicitly updated.

Include `minpocket-components.h` for the approved MinPocket component family:

- `mp_ui_workspace_*`: an animated split view with category navigation, fixed
  section headers, scrolling rows, conditional help legends and modal ownership.
- `mp_ui_setting_row`: read-only values, switches, sliders, choices, navigation,
  nested sections and confirmed actions. A provider supplies these descriptors;
  the component owns positioning, drawing and interaction.
- `mp_ui_dialog_*`: standalone information, choice, slider and confirmation
  dialogs. These use the identical modal engine used by the workspace.
- `minpocket-layout.h`: fixed/growing row and column constraints, alignment,
  pixel snapping, actual layout metrics and explicit arena cleanup.
- `minpocket-motion.h`: the same monotonic motion scheduler used by the OS.

Clay allocates its bounded arena on the first layout on each UI thread, not at
library load. The caller can inspect `mp_ui_layout_get_metrics()` and release
it with `mp_ui_layout_release()` after the last UI call. Calls preserve any
previous current Clay context. The UI runtime exports the pinned Clay
symbols that the public `CLAY()` macros call (part of the UI ABI, see `make check-abi`). A layout failure returns an error instead of using a private layout
fallback. Fixed-zero children use size=0 and weight=0; growing children require
a positive weight. Each layout accepts at most 64 children. Coordinates must
stay within -8192..8192 and dimensions within 0..8192.

`mp_ui_canvas` accepts signed pixel strides, supporting normal app surfaces and
the MP1's rotated scanout. Workspace/dialog components use the approved 960×720
canvas. A row provider must write at most 16 rows. A workspace supports up to
16 categories and 16 choices per selector. Category and choice labels remain
borrowed; keep them valid until the component closes. Dialog titles are below
96 bytes, messages below 160 bytes, and accept labels below 32 bytes. Invalid
standalone-dialog input returns -1. Slider values range from 0 through 65535.
Descriptions should stay below six rendered lines.

The workspace controls the first 52 pixels as an app-owned header. Its modal
backdrop begins below that header. Capital-height lettering aligns with the
header icon; descenders keep their own space. The status tray remains OS-owned.
Theme colors come from `mp_ui_component_theme`; no application needs to copy
widget drawing code to match Settings.

### Independent choice dialog

```c
#include <minpocket-components.h>
static const mp_ui_choice durations[] = {
    {"Never", 0}, {"30 seconds", 30}, {"1 minute", 60},
    {"2 minutes", 120}, {"5 minutes", 300},
};
mp_ui_dialog dialog;
int result = mp_ui_dialog_open(&dialog, &(mp_ui_dialog_config){
    .kind = MP_UI_WORKSPACE_CHOICE_MODAL,
    .title = "Duration",
    .choices = durations, .choice_count = 5, .value = 0,
    .accept_action = 1, .cancel_action = 2,
});
/* Check result. Draw clean app content before each dialog draw. */
/* mp_ui_dialog_key returns the selected value on accept_action. */
/* mp_ui_dialog_draw paints on the app's mp_ui_canvas. */
```

`examples/workspace.c` is a complete `.app` consumer with synthetic data. It
uses the same headers, runtime implementation, modal engine and appearance as
Settings. Its values affect only the example. Build `workspace-example` and
bundle it with `examples/workspace.manifest.json`. The manifest requires UI
1.6.0-r1. `make check-components` exercises both public standalone dialogs and
the workspace, weighted layout, invalid constraints and rotated-surface parity.

The launcher compiles this same component core into its early binary but does
not initialize Clay until a component is actually used after the second refresh.
It does not load a late SDK runtime to draw its boot frames. The post-second
`/run/minpocket-ui-profile` report records whether the arena remained unallocated
through both display milestones. Layout memory and draw cost require target
measurements; host measurements are not device performance claims.

For SDK app events, use `mp_ui_workspace_input` and `mp_ui_workspace_update`,
then apply their returned action/value to the app's model. The SDK maps buttons,
owns 400/80ms held-direction timing, ignores duplicate kernel repeats and cancels
held navigation when focus or modal ownership changes. Use `workspace_wait` as
the event-loop deadline. Standalone dialogs expose matching `dialog_input`,
`dialog_update` and `dialog_wait` functions. The `*_key` functions are for
consumers that already have managed logical input, such as the launcher.


### Status beside switches and nonselectable footer messages (UI 1.7.0-r1)

`mp_ui_workspace_draw_noted` accepts the same arguments as `mp_ui_workspace_draw`,
plus a borrowed `mp_ui_workspace_notes` pointer. Set `rows[index].text` for a
status immediately before that row's switch. `color` supplies RGB text color;
`selected_color` optionally supplies a contrasting color on the selection.
Set `footer.text` for a wrapped, nonselectable message above the legend bar.
It reserves space while visible and follows the modal backdrop. Null/empty
notes draw nothing. Input, selection and help remain owned by the workspace.
Existing structures and the original draw API keep their ABI and pixels.
See `examples/workspace.c` for an independent consumer.


### System menu controls (UI 1.8.0-r1)

`minpocket-controls.h` exposes the current confirmation layout and directional
repeat policy. The OS publishes only these nonsecret values in a root-owned,
read-only `/run/minpocket-controls` file after persistent settings load. SDK UI
threads cache the profile for at most 250ms. Applications do not read private
system settings or implement another keyboard-input workaround.

Use `mp_ui_controls_policy()` for delay/interval values. Use
`mp_ui_controls_code(physical_code)` in a thin menu adapter to normalize
physical A/B events into logical A-confirm/B-back. Shared workspace input,
`mp_ui_input`, dialogs, picker prompts and the attached keyboard already use
this policy. The confirm/back glyph and label helpers keep custom menu legends
consistent. Retain raw codes for gameplay and physical input diagnostics.

The policy defaults to A confirms, 400ms initial delay and 80ms repeat interval.
Valid delays are 400..1000ms in 100ms steps. Valid intervals are 50..150ms in
10ms steps. Keyboard direction holds use these values; accent, selection and
delete holds retain their own gestures. Input remains exclusive to the keyboard.
`mp_ui_controls_configure` supplies an explicit policy for the OS, examples or
isolated tests. Normal application UI follows the published system profile.
See the workspace example's About page. Existing ABI 1 structures stay unchanged.

### Keyboard shortcuts and controller catalog (UI 1.9.0-r1)

`minpocket-keyboard-settings.h` exposes the validated keyboard shortcut policy.
The OS stores one permutation and publishes `/run/minpocket-keyboard-settings`
as root:root 0644. The shared keyboard snapshots it on open. Its input mapping,
footer glyphs and every SEL help page use that snapshot. No application event
forwarding or per-application keyboard settings are required. Directions, the
system A/B convention and SEL remain reserved. Delete, Cut selection, Previous
layout, Next layout, Text focus/selection, Space and Accept/Next can use X, Y,
L, R, L2, R2 or Start. Choosing an occupied button swaps assignments. Reset
restores the original bindings. An open keyboard preserves its snapshot until
close, so a configuration change cannot reinterpret a held-button release.

`mp_keyboard_settings_read`, `mp_keyboard_settings_swap` and the shortcut
name/label/glyph helpers are public. `mp_keyboard_settings_configure` supports
isolated tests. Packed values must represent a complete seven-button
permutation; malformed values fall back to the existing defaults.

`minpocket-controllers.h` exposes `mp_ui_controllers_read`. Supported input
providers publish stable device IDs, transport, names and assigned player
numbers in `/run/minpocket-controllers`. Player numbers start at one and follow
the connected device order. Store identity independently of player number.
The initial provider detects the MP1 buttons/stick as one controller. Power
and headphone devices are excluded. Bluetooth pairing and external controller
input providers remain separate future work; the catalog does not advertise
unsupported devices. A future Bluetooth provider can reuse the same identities,
ordering and transport fields. The OS retains disconnected identities when
reordering connected devices. Consumers can read the catalog without access
to private settings.

`mp_ui_workspace_draw_page` adds an optional named subpage header while keeping
existing workspace structures and draw functions compatible. Settings uses
this shared Clay component for its Controllers and Keyboard pages. The
workspace example shows the current keyboard Delete binding and controller
count on its About page.

### Glyph values and choices (UI 1.9.1-r1)

`mp_ui_workspace_draw_glyphs` accepts optional borrowed `mp_ui_workspace_glyphs`
with 32x32 masks for row values and choice-dialog entries. Each non-NULL mask
replaces that value's text and uses the same ink-centered renderer as controller
legends. Selected glyphs use the selected text color. Unset entries retain the
existing text behavior. Existing row, choice and workspace structures remain
unchanged. The older draw functions call the same renderer without glyphs.
Settings uses this API for Keyboard bindings, reserved SEL, and the shortcut
button picker. The workspace About example displays its Delete binding with
the identical public glyph helper and renderer.

### Unavailable controls (UI 1.10.0-r1)

`MP_UI_SETTING_DISABLED_SWITCH` and `MP_UI_SETTING_DISABLED_SLIDER` display
muted controls for explicitly planned unavailable features. They retain row
help and focus navigation, ignore Accept/Left/Right, and omit the action legend.
They never emit a setting action. Existing structure layouts and exported
symbols remain unchanged. Use `mp_ui_setting_disabled` to check these kinds.
The workspace example includes an unavailable feature. Settings uses them for
future music and preview playback at the owner's explicit request.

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

### Gallery components (UI 1.28.0-r1)

`minpocket-gallery.h` adds the image grid (`mp_ui_gallery_*`) and the full-screen image viewer
(`mp_ui_image_viewer_*`). Apps supply the pixels and captions. Clay places the tiles, and the native renderer
draws them in the Apps grid style. See [the SDK README](README.md#gallery-image-grid-and-viewer-ui-1280-r1),
`examples/gallery.c` and `make check-gallery`.
