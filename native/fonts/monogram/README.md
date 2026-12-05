# Monogram

The owner selected Monogram as the MinPocket Default font on 2026-11-07.

- Creator: Vinícius Menézio / datagoblin.
- Upstream: https://datagoblin.itch.io/monogram
- Download: upstream `monogram.zip`, version 1.1.0, retrieved 2026-11-07.
- License: CC0 1.0 Universal, https://creativecommons.org/publicdomain/zero/1.0/.
- No attribution, credits screen or copyright-notice retention is required.

The JSON and PNG are the original bitmap assets. The creator's credits file
is retained here as source provenance, not as a required launcher credit.
The bitmap JSON contains 390 glyphs, including lowercase, punctuation and
extended characters. Normal glyphs have five columns and twelve rows, with a
six-pixel advance. Five accented/extended glyphs overhang this width; preserve
their source bits through column seven. Bits run from the leftmost pixel in bit 0.

Run `python3 native/fonts/monogram/generate.py` after changing the upstream
source. `--check` verifies reproducibility. The generated C table preserves
every source row. The launcher embeds this table without loading a font file,
parsing JSON, rasterizing TrueType, or allocating a runtime font cache.

Render at integer scales. The normal capital and digit ink occupies seven
rows, starting at source row three. The drawing API anchors its Y coordinate
at that capital top; accents can extend above it and descenders below it.
The full twelve-row cell remains intact. Nominal cell height and visible
digit height are different metrics.
