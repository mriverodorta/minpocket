# Pixelarticons

The SVGs are from the free Pixelarticons 2.4.2 package by Gerrit Halfmann.
They are covered by the adjacent MIT license.
Source: https://github.com/halfmage/pixelarticons

Regenerate `native/pixelarticons-art.h` with `design/compile-pixelarticons.cjs`.
The generator uses Playwright and Chromium. The launcher builds from the
generated header and applies the theme palette when it draws the icons.

The shared WOFF2 includes the original 2.4.2 glyphs and local MinPocket glyphs.
Keep the WOFF2 and its generated `codepoints.json` together. They are build inputs.
Generate the launcher's 8-bit coverage bitmap cache with
`node design/compile-icon-font.cjs` from the project root. This tool uses
Playwright Chromium and honors `MP_ICON_CHROMIUM` to select a browser binary.
`MP_ICON_FONT_SIZE` selects a whole-pixel size from 16 to 54. The default is 32.
Set `MP_ICON_FONT_OUTPUT` to generate a comparison header at a separate path.
Set `MP_ICON_FONT_EXTRA` to a comma-separated list of glyph names to include in
that header, such as `mp1-button-start-filled,mp1-button-up-outline`.
Run with `--check` using the same browser and size to check the generated header.
The regular Buildroot compile consumes that header directly. It does not need
Chromium or an outline renderer.

The first-frame navigation rail and the Settings icons share the prepared
coverage cache. The status bar starts after the second refresh and retains
its indexed battery and Wi-Fi animation artwork.
