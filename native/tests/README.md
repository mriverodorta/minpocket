# Component checks

Run `make check` on Linux (see the top-level README for packages). The checks
use synthetic fixtures only and need no device, personal library, downloaded
artwork or secrets. The scraper's network layer is mocked.

`scripts/check.sh` runs, in order: generated-source checks, boot-cache and boot
permission tests, ScreenScraper authentication encoding, the SDK checks
(`native/sdk/Makefile`, including Clay components and the ABI baselines in
`native/sdk/abi/`), session services and the app platform
(`native/session/check.sh`, `check-startup.sh`,
`native/apps/platform/check-temporary-source.sh`), screen documents, the
scraper, the File Manager core, and the renderer, indicator and asset-cache
tests in this directory.

SDK checks that read an installed system (themes in `/usr/share/minpocket-themes`,
fonts in `/usr/share/minpocket/fonts`) are skipped unless
`MP_CHECK_SYSTEM_ASSETS=1` is set. On a disposable root test host, run
`scripts/install-test-assets.sh` first; CI does this in its job container. Some tests in this
directory exercise device paths or the private Buildroot toolchain and are not
part of `make check`.

These checks do not qualify a flashable image, emulator or save workflow.
