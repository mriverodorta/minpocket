# MinPocket

A fast, game-focused Linux experience for the **MiniLoong Pocket 1**.

MinPocket brings a native C interface, pixel-art styling and a small operating
system together around one goal: making it easier to choose something to play.

![MinPocket Home on the MiniLoong Pocket 1](docs/images/minpocket-home.png)

## Features

- **Game-focused Home.** Browse artwork cards with selected-game information,
  full-screen backgrounds and animated navigation.
- **Native pixel interface.** Monogram typography, Tokyo Night Storm colors,
  authored icons and consistent layout and motion.
- **Live status.** Battery level and charging animation, Wi-Fi signal strength
  and a 24-hour clock.
- **Fast startup.** A tailored boot path and saved-Home cache prioritize the
  first displayed frame. Background services start after the initial frames.
- **Efficient artwork.** Prepared image derivatives, bounded RAM caching and
  parallel LZ4 compression reduce repeated work while preserving original media.
- **Hardware-focused design.** Direct DRM presentation, physical controls and
  60 Hz operation on the MP1's 960 × 720 display.

The sidebar brings together **Search, Home, Library, Favorites, Collections,
Discovery and Settings**. Display and power controls live inside Settings.

## Architecture

| Layer | Implementation |
|---|---|
| Boot | U-Boot, bounded FIT loading and saved-Home handoff |
| System | Buildroot, musl and a native C launcher running as PID 1 |
| Display | Direct DRM presentation with ordered drawing layers |
| Interface | Clay layout and shared components in the MinPocket SDK |
| Applications | App platform (`appctl`), packaged apps, session services and SDK libraries |
| Storage | Read-only `/usr` system image, exFAT Data partition, cache slots and persistent asset cache |

## Build

The native build and the component checks run on Linux. The GitHub workflow
uses a `debian:trixie` container; install the same packages locally:

```sh
apt-get install build-essential pkg-config python3 curl libdrm-dev libfdisk-dev \
  libjson-c-dev libarchive-dev libmbedtls-dev liblua5.4-dev libcurl4-openssl-dev \
  libpng-dev libjpeg-dev zlib1g-dev python3-pil python3-fonttools
make native
make check
```

`make native` replays the Buildroot package recipes in
`production/package/*/` with the host compiler: the launcher and session
services, the app platform with the shared SDK libraries, and the scraper. It
also builds the SDK examples, File Manager and Input Plus. Output goes to
`build/native/`. The device programs target the MP1 kernel, display and input
integration; the launcher runs as PID 1.

For the Buildroot userspace archive:

```sh
./production/build-rootfs.sh
```

This command requires Docker, curl and a SHA-256 utility. It verifies the pinned
Buildroot download and writes its output to `build/buildroot/`. Boot
integration uses the matching MP1 kernel, device tree and firmware sources.

### ScreenScraper application authentication

Normal builds contain no ScreenScraper application credentials. Approved release
builders can set `MP_SCREENSCRAPER_AUTH_FILE` to a private file outside this
repository. The native and Buildroot build scripts read only the file path from
the environment and embed only `devid` and `devpassword`. Personal account and
separate debug credentials remain excluded. The private file requires mode 0600
or 0400 and accepts `key: value` or `key=value` fields.

Validate the file with `python3 scripts/screenscraper-auth.py check FILE`.
Diagnostics report readiness without showing values. Generated authentication
includes are private build inputs, excluded from source exports. Their encoding
only obscures casual inspection; distributed binaries cannot keep these values
secret.

## Roadmap

- Game launching, save states and resume.
- Library search, favorites, collections, discovery and recently added indexing.
- Complete board-source packaging and SD-image builds.

## Contributing

```sh
make check
make audit
make setup-hooks
```

Component checks cover the SDK and its Clay components, ABI baselines, session
services, the app platform, screen documents, the scraper (network mocked),
File Manager, rendering, indicators, cache recovery and boot-cache framing. They
use synthetic fixtures only. SDK checks that need an installed system (themes
and fonts under `/usr/share`) run on a disposable root test host after
`scripts/install-test-assets.sh`, with `MP_CHECK_SYSTEM_ASSETS=1`; CI does this. The source audit also runs through the commit and push
hooks. GitHub Actions checks source changes, component tests and userspace builds.

| Directory | Contents |
|---|---|
| `native/` | Launcher, session services, device integration and component tests |
| `native/sdk/` | MinPocket SDK: libraries, Clay components, ABI baselines, examples, bindings |
| `native/apps/` | App platform, File Manager and Input Plus |
| `native/scraper/` | Scraper app and worker |
| `boot/` | FIT loader, cache handoff, U-Boot modifications and host loader tests |
| `design/` | Theme tokens, selected icons and layout compilers |
| `framework/` | Declarative screen schema and examples |
| `production/` | Buildroot packages, MP1 configuration, kernel recipe, `/usr` system image, cache slots and network scripts |
| `scripts/` | Source audit, build and check helpers |

## License

The launcher uses **GPL-2.0-only**. Individual boot components also identify
**GPL-2.0-or-later** in their headers. See [LICENSE](LICENSE) and
[THIRD_PARTY.md](THIRD_PARTY.md) for the vendored libraries, fonts, icons
and codecs.

Game artwork shown in the documentation retains its respective owners'
copyrights. The source-code license does not cover that artwork.
