# Screen documents and component registry

This is the shared authoring foundation for MinPocket's future visual editor and
native framework. `components.json` is authoritative metadata. The generator
produces JSON Schema, TypeScript document types, and native component descriptors
from that file. `screen.generated.ts` exports `COMPONENT_REGISTRY` and
`REGISTRY_HASH` alongside the document types for direct editor imports. The editor
must not maintain a second property/default list.

The current launcher continues to use its existing Home implementation. This
module does not replace that screen, add a web runtime, mount application storage,
load assets, or initialize a service during boot. The browser editor, WebAssembly
bridge, current Home import, and adapters for compound widgets follow separately.
The existing `.app` session SDK remains unchanged.

## Version and compatibility contract

A source document declares `format: "minpocket.screen"`, document `version: 1`,
its registry name and registry revision, and a version on every component node.
IDs remain stable when nodes move. Normalized exports also carry `registry_hash`;
the compiler rejects a stale hash. Hand-authored documents may omit it, but editor
exports must normalize and record it. Native tables include the full catalog SHA-256
and each used component's definition SHA-256. Native validation rejects mismatched
format versions, registry revisions, fingerprints, or component implementations.
Unknown document fields and unsupported properties fail before compilation.

Document version identifies the tree/data model. Registry revision identifies the
common layout/style and component catalog. Component version identifies one
component's property/behavior contract. These versions do not replace the `.app`
manifest version or session SDK ABI. No automatic migration of unknown documents
is attempted. A future incompatible model needs an explicit converter.

Generated C tables contain native pointers and compile with matching framework
headers. They are source artifacts, not a portable on-disk binary format. Do not
serialize a C struct or cast downloaded bytes to these structures.

## Initial components

| Stable ID | Component | Native implementation |
|---|---|---|
| 1 | `container` | Nested row, column, or overlay layout |
| 2 | `text` | Monogram, physical ink-height font sizes, wrapping and ellipsis |
| 3 | `image` | Borrowed prepared RGB pixels; contain, cover, or stretch |
| 4 | `button` | Text component with focus and named activate/back actions |
| 5 | `spacer` | Sized/flexible empty layout item |
| 6 | `progress` | Horizontal or vertical 0–100 progress |

Six components provide the initial tree vocabulary. Compound widgets such as the
existing status bar, carousel, and navigation rail do not yet have screen-document
adapters. They must retain their existing controllers/caches when those adapters
are added. Unimplemented components never become silent placeholder renderers.

`components.json` defines properties, defaults, bounds, enum choices, allowed
binding targets, child support, and focus defaults. Built-in IDs and versions must
remain stable. Extension IDs start at 1024. Native code supplies measure/paint
callbacks through `mp_screen_registry_add`, or attaches them to generated extension
metadata through `mp_screen_registry_implement`. Duplicate identities and attempts
to replace built-in implementations fail. Registry/descriptor memory must outlive
its screens. Extension hooks receive no OS privileges through this API.

A project catalog can include the core definitions and its extension metadata.
Use `--catalog PROJECT/components.json registry --output-dir PROJECT/generated`.
The native Makefile accepts `REGISTRY=PROJECT/generated/components.generated.c`.
Register implementations for used extension definitions before opening a screen.
Metadata and implementations must agree on registry and component fingerprints.

## Documents

See the complete examples in `examples/`. The three generic templates cover full
screen, a 60px sidebar, and a transparent top-right status region. They use
synthetic labels and illustrative bindings, not real battery/clock providers.
They do not decide the web editor's layout or redesign the launcher.

```json
{
  "format": "minpocket.screen",
  "version": 1,
  "id": "example",
  "registry": "minpocket.core",
  "registry_version": 1,
  "viewport": {"width": 960, "height": 720},
  "tokens": {"colors.background": "#24283b"},
  "root": {
    "id": "root",
    "component": "container",
    "version": 1,
    "layout": {"flow": "column", "padding": {"top": 32, "left": 32}},
    "style": {"background": "$colors.background", "background_alpha": 255},
    "children": [{
      "id": "title",
      "component": "text",
      "version": 1,
      "props": {"text": "Example", "font_size": 36, "max_lines": 2},
      "bindings": {"text": "selection.title"}
    }]
  }
}
```

The root fills the viewport. Position nested containers instead of resizing or
moving the root. Dimensions use integer pixels, `"auto"`, or `{"percent": 75}`.
Percentages refer to the parent's available content dimension, after the child's
margins. Grow/shrink share remaining row/column space. Margins never collapse.
The gap applies only between visible children. Padding and borders consume space
inside the outer box. Offsets move ink/geometry without reflowing sibling slots.
Overlay children use their own start/center/end anchors. Row/column children use
parent justification/cross-axis alignment. This is a defined native flex subset,
not CSS. Percentage sizing in auto-sized containers uses the available constraint,
not a cyclic fixed-point/intrinsic-size calculation.

Layers 1–10 are global. Children inherit their parent's layer unless overridden;
explicit lower layers remain valid. Equal layers keep document preorder. Layers
are ordering buckets, not ten framebuffer allocations. Rectangular parent clipping
persists across layers. Bounds expose outer and content rectangles for selection
outlines and property inspectors.

The shared `BoxStyle` painter draws backgrounds, borders, radii, pixel frames,
shadows, blur and blend effects. Decorations apply to each node's box. Text/image/
progress ink renders afterward; decoration blur and blend modes do not filter
primitive ink or flatten the subtree. Opacity multiplies down the tree and applies
per primitive, rather than creating an isolated CSS compositing group. Child
clipping uses the rectangular content region. Radius shapes decorate the box;
they do not supply a rounded subtree mask. These are explicit native semantics.

Monogram sizes use physical capital height, not browser CSS font size. Standard
line boxes preserve spacing across capitals, descenders, and accents. Accent ink
can extend above the line box while respecting ancestor clipping. Text wraps at
word boundaries, caps at `max_lines`, and uses ellipsis when requested. Image
sampling uses nearest neighbor; providers should supply prepared asset-cache
sizes where available. Colors use RGB `#RRGGBB` or `$token.name`; tokens resolve
at compilation. Alpha/opacity uses integers 0–255.

## Data, navigation, and assets

Bindings name application-provided data. They are not JavaScript, Python, JSONPath
expressions, shell commands, or executable URLs. `visible` and `enabled` apply to
all components. Text/button support `text`, image supports `asset`, and progress
supports `value`. The registry lists the exact allowed targets.

A native binding callback returns a typed snapshot or requests the authored
fallback. Wrong types, out-of-range progress, unknown assets, and overlong strings
fail layout. Strings and image leases remain valid until the next layout/close.
A successful layout snapshots the bindings; rendering does not repeatedly read
changing data. Hosts own scheduling and must request layout after data changes.
Layout/render calls stay on one thread; worker results enter through host state.

Assets declare stable IDs, package-relative paths, and intrinsic dimensions.
The engine never opens paths or decodes files. The host provides borrowed cached
pixels. No callback means a missing image leaves its authored layout allocation.
An asynchronous provider can return unavailable and request another layout when
ready. Preserve original artwork and use the existing asset cache in integrations.

Navigation targets stable focusable node IDs. The engine skips hidden/disabled
nodes during default next/previous navigation. Explicit directional targets fail
when unavailable; they do not silently choose another destination. Focus moves to
a remaining eligible node when visibility changes. Named `activate`/`back` actions
are returned to the host, which decides behavior. Document actions cannot rebind
hardware A/B, consume the global function-button gesture, or execute commands.
Visual focus variants, animation timelines, and arbitrary event scripts are not
part of format 1. Existing native motion remains available to compound adapters.

## Tooling and native use

```sh
# Regenerate after a catalog change, or fail CI when generated files drift.
python3 scripts/minpocket-screen.py registry
python3 scripts/minpocket-screen.py registry --check

# Full semantic validation supplements JSON Schema's structural checks.
python3 scripts/minpocket-screen.py validate framework/screens/examples/sidebar.json
python3 scripts/minpocket-screen.py compile framework/screens/examples/sidebar.json \
  --output /tmp/sidebar.c --symbol sidebar_screen --normalized /tmp/sidebar.json

# Portable foundation archive; use the matching compiler/archiver for MP1.
make -C native/screen OUT=/tmp/minpocket-screen
native/screen/check.sh localdev/screen-foundation/checks
```

Include `native/screen/screen.h` and the generated document table. Initialize a
registry, attach extension hooks if needed, and call `mp_screen_open`. Then call
`mp_screen_layout`, inspect bounds/focus, and call `mp_screen_render` on a caller-owned
logical surface. Normal and MP1 portrait-stride surfaces produce identical pixels.
The host owns clearing/compositing the destination; use an opaque root background
for a standalone screen. Release the screen with `mp_screen_close`.

The archive is a framework integration/build target, not a reintroduced link-in
session SDK. It contains no session transport, hardware ownership, or application
runner. The existing shared `.app` SDK remains the only managed session interface.
No new runtime pack or launcher boot dependency is activated by these sources.
A future shared screen runtime and browser bridge can use this same core.

Limits: 1 MiB JSON, 128 nodes, depth 16, 32 children per container, 32 component
definitions, 16 properties per component, 64 assets, 4095 UTF-8 bytes per text
property, eight text lines, and 1,048,576 viewport pixels. The validator rejects
bounds violations, duplicate JSON/node IDs, unresolved references/tokens, invalid
Moonstone geometry, escaping asset paths, and unsupported versions. No editor
layout library should replace native geometry when exact previews are required.

The checks cover schema/TypeScript compatibility, deterministic output, malformed
input, registry drift, tree bounds, flex geometry, margins, bindings, navigation,
plugin registration, opacity, clipping, layer ordering and native portrait pixels.

Text nodes retain the complete source paragraph. `max_lines` limits rendering to
1–16 fixed font line boxes. `sentence_ellipsis` prefers a complete sentence on the
last visible line before applying whole-word ellipsis. `last_line_anchor` reserves
one line advance in a column while allowing earlier title lines to extend upward.
Keep enough space above this anchored title. Width changes remeasure row children
before the parent computes its height.
## Scroll container

Use a `scroll-container` with a bounded width and height. Set `props.axis` to `vertical`, `horizontal`, or `both`. Children use the regular row, column, and overlay layouts. The scroll viewport clips to its content area and preserves the children's measured sizes along the scrolling flow.

Forward controller input through `mp_screen_navigate()`. Explicit navigation links take precedence. Inside a scroll container, the framework can choose a directional target among its focusable descendants. Navigation and `mp_screen_focus()` reveal the focused item. The framework keeps scroll offsets across layout updates and clamps them to the content bounds. Apps can read or set offsets with `mp_screen_scroll_position()` and `mp_screen_scroll_to()`.

