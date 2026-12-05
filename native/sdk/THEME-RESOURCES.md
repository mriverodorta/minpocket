# Theme-owned fonts and icons

Theme sources can provide fonts, semantic icon families, and named decorative
icons. These resources use the same text renderer, components, and Clay scene
interpreter as the launcher, Settings, and SDK applications.

The operating system keeps Typeface and Icons as independent preferences. A
theme switch does not change either preference. **Apply theme defaults** applies
the theme's recommendations explicitly. A user can select a font from one pack,
icons from another pack, and a third pack's screen layout.

Resource catalogs require minpocket-sdk 1.5.0-r1. Tintable named icon assets
require minpocket-ui 1.17.0-r1. Applications that call the catalog APIs must
declare the SDK minimum in their manifest.

## Source format

Add this optional object to a theme's existing `theme.json`:

```json
{
  "resources": {
    "fonts": [
      {"name": "My Theme - Regular", "file": "fonts/regular.ttf", "license": "fonts/OFL.txt"}
    ],
    "icon_sets": [
      {
        "name": "My Theme - Icons",
        "fallback": "lucide",
        "license": "icons/LICENSE.txt",
        "mapping": {
          "home": {"file": "icons/home.svg"},
          "folder": {"file": "icons/folder.png"},
          "star": {"file": "icons/symbols.otf", "glyph": "F005"}
        }
      }
    ],
    "icons": {
      "brand": {"file": "icons/brand.svg", "width": 64, "height": 64, "mask": true},
      "platform": {"file": "icons/platform.png", "width": 96, "height": 96}
    }
  }
}
```

The mapping keys come from `native/icons/semantics.json`. Semantic families
provide every SDK glyph at 32px and 48px. Unmapped glyphs inherit the named
built-in family: `lucide`, `material`, `phosphor`, or `tabler`. Battery levels,
controller prompts, warnings, Wi-Fi states, and task indicators retain their
system meanings. Mapping a glyph changes its shape, not its behavior.

Named icons use `asset:brand` or `asset:platform` in any declarative `icon` or
`image` node. `mask: true` compiles the alpha channel into tintable coverage.
The node's `color` and `focus_color` control its tint. Otherwise, the icon retains
its RGBA colors. Transparent backgrounds work in both modes.

```json
{"type":"icon","id":"brand","bind":"asset:brand","width":64,"height":64,"color":"accent"}
```

## Compilation

Use `production/theme-tool.py` with Pillow and fontTools installed. SVG sources
also require Node and `@resvg/resvg-js` in the host's module search path. SVGs
must contain self-contained vector shapes. Scripts, external links, embedded
images, entities, and system-font text are rejected. Convert SVG text to outlines.

```sh
python3 production/theme-tool.py path/to/theme.json output
```

TTF and OTF outline fonts compile into a restricted static TrueType subset.
The compiler flattens component outlines and converts cubic CFF outlines. It
removes hinting and OpenType shaping/kerning tables. The current renderer uses
character advances without those optional layout features. Compiled faces use
new internal names and preserve copyright/license records. Settings retains the
resource name supplied by the theme author. Variable fonts compile to a static face
at their default coordinates. An optional `axes` object selects coordinates,
such as `{"wght":500}`. Text faces must include printable ASCII. The renderer
uses Inter, then Monogram, for missing characters. Icon-font mappings require
explicit hexadecimal Unicode codepoints. The compiler rejects missing glyphs.

Each pack can contain two text faces, two semantic families, and 24 named icons.
Names contain 1–63 printable ASCII characters. Font files have a 4MiB limit.
Compiled font/icon resources have a 10MiB total limit. Named icons and ordinary
images share a 4MiB decoded budget and 32 cache entries. Icons have a 512px edge
limit. Fonts and icon sets must include their license files.

The compiler writes `resources/catalog.mpr`, `font-N.ttf`, `icons-N.mpi`, copied
license notices, and checked `.mpa` assets. The device does not parse SVG, source
JSON, or icon-font mappings. Compile fonts from trusted sources before installing
a pack. Theme packs cannot contain executable rendering or navigation code.

## Stable identifiers and SDK catalog

Built-in font IDs 0–5 and icon IDs 0–4 remain unchanged. Resource IDs use:

```c
font_id = MP_STYLE_FONT_COUNT + theme_id * MP_STYLE_RESOURCE_SLOTS + slot;
icons_id = MP_STYLE_ICON_COUNT + theme_id * MP_STYLE_RESOURCE_SLOTS + slot;
```

Theme IDs are 1–15 and slots are 0–1. Theme 0 remains the embedded MinPocket
Default. Put these integer IDs in the existing `recommended.font` and
`recommended.icons` fields when the pack should recommend its bundled resources.

```c
for (unsigned i = 0; i < mp_style_font_count(); ++i) {
    unsigned id = mp_style_font_at(i);
    const char *label = mp_style_font_name(id);
    /* Supply id and label to the ordinary shared choice component. */
}
```

Use `mp_style_icon_count`, `mp_style_icon_at`, and `mp_style_icon_name` for icon
families. An invalid catalog index returns `UINT32_MAX`. Call catalog APIs after
the host's display milestones. Ordinary SDK applications follow the root's
published style automatically and receive the existing style-change event.

The catalog refreshes at most once every two seconds. It searches
`/media/Data/System/Themes/<id>/resources`, then the corresponding installed
system theme directory. Resource files require checked lengths, CRCs, safe file
permissions, and no symlink components below the theme root. Invalid or removed
resources cannot replace a successfully loaded style. The renderer keeps a
readable default on a new process's failed selection. Preferences remain intact.

Custom font mappings unload after a successful font change. Icon mappings remain
valid for the process lifetime, as required by the existing borrowed-mask API.
Install or replace complete packs with the consumer stopped, then restart it.
This avoids mixing a new manifest with already mapped resources from an old pack.

All resource discovery and rasterization occur after the launcher's second
refresh. The embedded Default first frame performs no resource catalog reads.
Resource support does not change low-battery thresholds, blinking, red critical
indication, or real low-voltage protection.

Tray labels fit their fixed bitmap bounds when a bundled face is wider than the
configured text size. Battery fitting considers every percentage group, including
unequal digit advances. The tray reserves dormant provider space separately from
its visible width. These adjustments keep battery and clock indicators visible
without changing the selected face or the low-battery protection policy.
