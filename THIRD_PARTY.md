# Third-party source, fonts and icons

| Component | Source | License | Included notices |
|---|---|---|---|
| Clay UI layout (with MinPocket adaptations) | https://github.com/nicbarker/clay | Zlib | `native/vendor/clay/LICENSE.md`, `MINPOCKET-PATCHES.md` |
| stb_truetype 1.28 | https://github.com/nothings/stb | MIT or Unlicense (public domain) | license text at the end of `native/vendor/stb/stb_truetype.h` |
| LZ4 1.10.0 | https://github.com/lz4/lz4/tree/v1.10.0/lib | BSD-2-Clause | `native/vendor/lz4/LICENSE` and source headers |
| Near-lossless pixel preprocessing | https://github.com/webmproject/libwebp/blob/v1.5.0/src/enc/near_lossless_enc.c | BSD-3-Clause and upstream patent grant | `native/vendor/near-lossless/COPYING`, `PATENTS`, `AUTHORS`, `ORIGIN` |
| Monogram bitmap font 1.1 | https://datagoblin.itch.io/monogram | CC0-1.0 | `native/fonts/monogram/CC0-1.0.txt`, `upstream-credits.txt` |
| Pixelarticons 2.4.2 (generated pixel tables and codepoints) | https://github.com/halfmage/pixelarticons | MIT | `native/vendor/pixelarticons/LICENSE` |
| Lucide, Material Symbols, Phosphor and Tabler icons (compiled icon packs) | see `native/icons/README.md` | ISC, Apache-2.0, MIT, MIT | `native/icons/smooth/*-LICENSE` |
| Inter, Roboto, Source Sans 3, Noto Sans, Be Vietnam Pro (UI fonts) | Google Fonts, see `native/fonts/smooth/provenance.json` | OFL-1.1 | `native/fonts/smooth/*-OFL.txt` |
| tinyalsa 2.0.0 (host builds only, downloaded and verified) | https://github.com/tinyalsa/tinyalsa | BSD-3-Clause | upstream `NOTICE` |

The near-lossless adapter retains the upstream pixel algorithm and replaces
the WebPPicture wrapper with a bounded array API. It is not a WebP codec.

The UI fonts (`native/fonts/smooth/*.ttf`, static instances listed with their
upstream checksums in `provenance.json`) and the compiled icon packs
(`native/icons/smooth/*.mpi`) are included as binary files with their license
notices beside them. Their exact bytes are pinned in `scripts/audit-public.py`.
The SVG icon sources and the Pixelarticons web font are not included. The app
banners (`*.mps`) are MinPocket artwork under the repository license.

Patches under `production/patches/` modify upstream projects (the Linux kernel
RK817 driver and mbed TLS) and remain under those projects' licenses. The
`production/mali/` scripts adapt a separately obtained ARM Bifrost kernel driver
(GPL-2.0, revision in `upstream.json`); that driver source is not included.

The Buildroot recipe downloads Buildroot and its selected dependencies rather
than vendoring their source or binaries. Their respective licenses continue
to apply to generated distributions. No binary OS release accompanies this
source preview.
