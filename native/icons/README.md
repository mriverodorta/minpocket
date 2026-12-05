# Shared icon families

`semantics.json` defines stable semantic identifiers shared by the SDK and OS. `identities.generated.h` bridges existing immutable Pixelarticons coverage arrays to those identifiers. Unknown application artwork stays unchanged. The bridge hashes only 32×32 coverage masks and never treats a codepoint from one family as another family's codepoint.

`design/compile-style-icons.cjs` generates the four `.mpi` packs from the pinned SVGs in `sources/`. It requires Node and `@resvg/resvg-js`. The packs store a validated header followed by 32px and 48px grayscale coverage for every semantic glyph. Runtime loading accepts only bundled, fixed-name, read-only assets. The renderer does not parse SVG at runtime.

General icons preserve their upstream SVG geometry. The authored smooth control badges, horizontal three-slot battery, Wi-Fi states and task glyphs retain MinPocket meanings across families. They use the family's stroke weight. Control letters are rendered from bundled Inter independently of the selected UI typeface. The MinPocket brand remains unchanged.

Keep the Lucide ISC/MIT, Tabler MIT, Phosphor MIT, Material Apache-2.0 and Inter OFL notices with the packs. The authored generation code and MinPocket state/control geometry use GPL-2.0-only. Icon choices do not change battery thresholds, protection, input ownership or key bindings.

Optional assets stay outside the first-frame CPIO. The minpocket-style runtime
uses the existing ZIP validation and immutable installation path. The protected
/usr/share/minpocket symlink resolves to the installed runtime after late setup.
