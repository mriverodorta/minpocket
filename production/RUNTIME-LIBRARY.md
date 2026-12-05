# Runtime library and saved Home

The production launcher reads game metadata and artwork from the SD Data
filesystem. Game data is no longer compiled into the production launcher or its
initramfs. The five design-reference games remain available as an explicit,
private Data import. Their originals under `design/games/` remain unchanged.

## Boot path

1. The vendor loader and MP1 U-Boot start as before. U-Boot reads the inline
   Linux FIT using its validated header size.
2. The last 8 MiB of the existing `minpocket` partition contain two 4 MiB startup
   slots. The FIT must finish before this reserved area. GPT does not change.
3. U-Boot validates each 512-byte header, selects the newest valid generation,
   and validates its bounded compressed body. A bad newest body falls back to
   the other slot. Missing or invalid slots do not prevent Linux startup.
4. U-Boot constructs one fixed, nonexecutable `minpocket-startup` CPIO entry and
   a trailer. It appends that archive to the verified base initramfs. Writable
   cache content never supplies a CPIO path or replaces `/init` or OS binaries.
5. Linux's existing initramfs support unpacks the combined archive. The native
   launcher validates and decodes the saved Home model entirely from RAM.
6. Normal Home components draw the selected record, neighboring cards, current
   typography and prepared background. This is the actual navigable view,
   rather than a screenshot hiding a different startup screen.
7. Only after the second confirmed refresh do Linux SD setup, Data mounting,
   library scanning, asset preparation, charging, Wi-Fi and SSH continue.

A fresh public image has no private game content or saved library. Its first
Home frame shows the empty state. Indexing then discovers games. Subsequent boots
show the last saved view. Files added while powered off appear after deferred
indexing. This intentionally gives a bounded saved view priority over a full
filesystem scan before first frame.

## Data layout

Qualified game launches select mGBA for GBA, Gambatte for GBC, Beetle Supafaust
for SNES, FCEUmm for NES, and PCSX ReARMed for PlayStation. GBC cartridge files use `.gbc`.
NES cartridge files use `.nes`; NES ZIP files require a recognized NES/Famicom
system directory. NES uses full-screen Pixel AA Fast and the Jeltron CRT texture.
GBC ZIP files require a recognized `gbc` or Game Boy Color system directory.
Original Game Boy selects Gambatte for `.gb` cartridges or recognized GB ZIP folders. RetroArch.app
seeds each system configuration once and preserves later user changes. GB and GBC
use separate Gambatte profiles. The GB palette stays in its own writable system
directory and does not change the GBC profile.

- `Roms/`: the default for new libraries, optionally grouped into console folders.
  Data setup and library indexing create `gb/`, `gbc/`, `gba/`, `nes/`, `snes/`, and `psx/` without replacing existing content.
  They also create the shared root `Bios/` directory and `Palettes/` with `gb/` and `nes/` (shared emulator palettes, 2026-12-02). Directory creation does not install BIOS or palette files or change emulator preferences.
  Existing `Games/` libraries remain valid. The scanner ignores capitalization in both root names.
- `Saves/` and `States/`: writable paths on primary Data. Emulator bundles receive
  these paths as `MP_SAVE_ROOT` and `MP_STATE_ROOT`. The emulator controls its file formats.
- `System/Library/catalog.mpl`: versioned, CRC-checked runtime index, up to 4,096 records.
- `System/Library/Assets/<asset>.card.mps`: prepared indexed card image and palette.
- `System/Library/Assets/<asset>.background.mps`: normalized background source.
- `System/Library/home.startup`: last prepared compressed startup view.
- `System/Library/home.state`: selected game, scroll and catalog generation fingerprint.
- `Cache/Assets/v1/`: existing prepared-image cache used during navigation.

## Secondary SD libraries

The launcher starts SD2 discovery through the deferred library worker. The secondary
controller uses the same post-refresh probe gate as primary SD. The worker reads the
physical second slot and mounts exFAT, FAT32, and ext4 volumes read-write where supported.
Ext4 retains existing Unix permissions. A read-only ext4 fallback skips journal replay. It indexes `Roms/` and `Games/` in place and stores the catalog
on primary Data. Common system aliases help classify ZIP and disc images. Removing
the card removes its games on the next refresh. The card identity and partition
number distinguish entries from games at the same path on other cards. The worker
leaves secondary saves and states on that card untouched.

The scanner recognizes `.gba`, `.gb`, `.gbc`, `.nes`, `.sfc`, `.smc`, `.md`,
`.gen`, `.zip`, `.chd`, `.cue`, `.iso`, `.pbp`, and `.m3u`. It does not execute
files or infer scraped facts. New records use filename metadata until an import
provides richer information. Discovery currently has a four-directory depth
limit. Imported design references have no ROM path and do not imply installed
or playable games. Emulator integration and the ScreenScraper client remain
separate work.

The Data partition remains exFAT and retains the existing first-boot expansion
process. Production uses Data at p3; private development uses p4. Both require
the MP1 SD controller, expected start sector, label, and mount checks. No eMMC
writes occur.

## Updates and cache safety

The native library tool serializes updates with a filesystem lock. It publishes
catalog and source files with temporary files, fsync and rename. The launcher
preserves the selected ID while replacing catalog generations. It stops the
asset worker before freeing the preceding model and source mappings.

After selection settles, the deferred helper prepares at most eight records,
their card sources, and one 960×720 background. It compresses this bounded view
with LZ4HC. The launcher uses the bounded LZ4 decoder. Preparation and compression
run after second refresh, with reduced process priority.

The `MPVIEW2` view uses the renderer's viewport/focus geometry to retain only
intersecting carousel cards and the selected game's details. Partly visible
cards count as visible. Unselected metadata/descriptions, ROM paths, asset paths,
and off-screen card images stay in Data. The chosen background remains one
lossless prepared full-screen image. No game or image identity controls culling.

Two bounded row-layout measurements accompany the visible records. They keep
later shelves at the same coordinates when an omitted card lacks artwork or
has a longer title. The full catalog replaces these temporary measurements
after second refresh. Legacy `MPVIEW1` caches remain readable. Preparation
revision `3` regenerates older views after second refresh. Input events remain
queued until this replacement, with a two-second recovery bound if Data fails.
Data readiness retries run every 16 ms during this brief partial-model stage.

Large views can use four independent LZ4 blocks. Their compressed and raw lengths
live in the CRC-protected disk header's reserved area (`MPLZ4B1`, up to four
blocks). The publisher uses four HC12 blocks for views of at least 1 MiB and
one block for smaller views. It no longer runs an unconditional second whole-view
compression pass. This rule applies to all libraries; it contains no game IDs
or artwork-specific decisions.

The launcher maps the RAM-resident compressed file instead of copying it into a
second allocation. It validates CRC and all block bounds before starting three
workers alongside the main decoder thread. Workers write disjoint ranges of one
bounded allocation. A worker-creation failure decodes that range sequentially.
The launcher joins all workers before parsing or drawing. Legacy single-block
views remain readable. Preparation revision `3` in `home.state` regenerates old
views after the second refresh without invalidating their first-frame fallback.
`/run/minpocket-home-decode` reports map, CRC, decompression and parsing costs;
writing this report also occurs after the second refresh.

The raw snapshot limit is 4 MiB. The disk slot limit includes a 512-byte header.
An oversized or failed preparation preserves the preceding valid snapshot.
Headers include version, bounds, CRC, ABI and generation. The inner model
includes the current layout/background ABI, selected record and relative scroll.
A stale layout ABI falls back to the empty view until deferred rebuilding.

The publisher invalidates the inactive slot header, flushes the body, and commits
its header last. The other valid slot remains available. Header and body CRCs
are corruption checks, not authentication. The native parser validates all
lengths, strings, identities, counts and image bounds independently. U-Boot
constructs the CPIO wrapper itself. The FIT updater excludes both slot extents.

A saved view may briefly show the last indexed state after external SD changes.
The full runtime model replaces it after the second frame. The prepared RAM
background serves as a fallback until the matching persistent asset is ready.

## Tools

Run `/sbin/minpocket-library` in the native system:

```
minpocket-library index /media/Data
minpocket-library import /media/Data /path/to/prepared-import
minpocket-library publish /media/Data GAME_ID SCROLL /tmp/home.startup
```

`import` accepts a validated `Library/catalog.mpl` plus referenced `.mps` files.
`design/home/export-runtime.py DESTINATION` migrates the existing private
reference pixels and metadata to that import format. It is not invoked by the
production rootfs build. A future scraper can produce the same normalized files.

The launcher invokes `refresh` internally after second refresh. Normal game
updates need neither a rootfs rebuild nor a U-Boot rebuild. Theme/layout code
changes can still require a launcher update and cache invalidation.

`production/dev/update.py` retains the safe SD FIT updater. Its usable capacity
excludes the final 8 MiB. `production/dev/update-uboot.py` backs up and verifies
an explicitly selected U-Boot package. It checks the SD controller, GPT names,
CID and boot ID. It preserves the loader prefix, GPT and Data boot sectors.

Read `/run/minpocket-home.json`, `/run/minpocket-launcher-profile`, and
`/run/minpocket-boot-report` through SSH for startup evidence. The launcher
reports saved-Home decoding separately from DRM allocation and drawing.

## Validation

`native/tests/runtime-home.sh` runs under the existing Linux builder. Sanitizers
cover first-frame geometry and the two-level background RGB bound, corrupt
and truncated snapshots, dynamic discovery/removal, and repeated catalog
replacement while asset workers are active.

`boot/test-startup-cache.py` compiles the actual U-Boot cache routines against
an in-memory SD. It checks generation selection, corrupt-body fallback, blank
slots, bounded initramfs extension and the two fixed CPIO names.

LZ4 is pinned to upstream v1.10.0. See `native/vendor/lz4/README.md` and LICENSE.
The fixed Cortex-A55 target uses IEEE Arm CRC32 instructions. Host tests retain
a portable CRC implementation and compare the standard `123456789` check value.

## Deferred background cache preparation

Background assets use the standalone near-lossless preprocessing algorithm from
libwebp v1.5.0 at quality 60. This bounds each prepared RGB channel change to two
levels. `native/vendor/near-lossless/` retains the upstream copyright, BSD
license, patent grant and origin. No WebP encoder or decoder is required.
The in-place adapter works in the launcher's existing x-major pixel layout;
tests compare it against upstream and the five device research outputs.

Only background kinds use this policy. Original downloads, normalized `.mps`
sources, cards, text and UI graphics remain unchanged. The background key uses
`v3n60` and its persistent file uses `MPACv2`, a 192-byte header followed by
bounded LZ4 blocks. Cards retain their existing raw `MPACv1` format and keys.
The header validates identity, dimensions, theme/fade parameters, quality,
decoded checksum and every compressed/raw extent. Invalid files regenerate
through the existing atomic rename path.

`asset-codec.c` prepares independent LZ4HC level-12 blocks using the main worker
plus up to three compression workers. Small assets use one block. Thread
creation limits preserve the same blocks through sequential fallback. Cache
workers run at background priority and start only after second refresh.
The RAM budget still covers retained pixels; temporary encoding buffers are
additional transient memory.

Saved Home publication reuses the matching persistent background when available,
otherwise it uses the same preparation path. It compresses large snapshots in
four parallel blocks, rather than unconditionally encoding the full snapshot
and all four blocks sequentially. Allocation/capacity failures can fall back to
the existing one-block format. Failed publication preserves the previous valid
snapshot. The boot decoder and `MPHOME1`/`MPVIEW2` transport remain unchanged.
The inner layout/cache ABI now includes the preprocessing revision, so stale
snapshots rebuild safely. Preparation runs after second refresh; boot only
reads, validates and decodes prepared data.

`/run/minpocket-cache-publish.json` records background preparation/reuse time,
compression time, bytes, block count and process peak RSS after successful
publication. These are cache-stage measurements, not complete scraping costs.
Original-image decoding, resizing and palette generation remain separate work.

Sanitizer checks cover exact upstream pixel equivalence, research payload
equivalence, background-only quality bounds, unchanged cards/source palettes,
compressed disk hits, corrupt-header recovery, invalid extents and worker
creation failures. Full-frame tests allow only the two-level background RGB
difference while preserving alpha and geometry.

All boot measurements use U-Boot entry to the first confirmed display refresh.
They exclude earlier vendor firmware and power-button timing. Warm reboots do
not qualify cold-power behavior. The initial library import and filesystem
expansion are excluded from steady-state benchmarks.

## Measured development build, 2026-11-08

The final Wi-Fi deployment uses the real saved-Home path, 60 Hz, USB power, and
Metroid Fusion selected. The CPU remains boosted to 1.8 GHz until first refresh.
The kernel and DTB are identical to the preceding build.

| Measurement | Before | Runtime library |
| --- | ---: | ---: |
| Three warm boots, ms | 836 / 836 / 836 | 766 / 767 / 767 |
| Median first refresh | 836 ms | 767 ms |
| Inline FIT size | 7,732,516 bytes | 5,635,408 bytes |
| Separate saved Home | Embedded fixtures | 716,578 bytes |
| First menu drawing | About 26 ms | About 6 ms |

The final median improves by 69 ms (8.3%). Saved-Home loading and decoding costs
about 9.6 ms in Linux. U-Boot reads and validates that bundle in about 33 ms.
U-Boot entry to handoff costs about 530 ms; Linux to first refresh costs about
200 ms. The overall counter measurement includes the intervening handoff time.
The existing SD throughput estimate counts FIT bytes only; cache-read time now
also falls within the broader SD-read interval. Do not treat that old estimate
as a new standalone card-speed benchmark.

The earlier 724 / 726 / 726 ms prototype used different embedded artwork and USB
power state. Its approximate 720 ms target remains useful, but this change was
compared directly against the current 836 ms build with matching artwork and
power. Cold-power behavior and a fresh-card private-reference import still need
separate qualification. Existing-card updates, SD persistence, repeated warm
reboots, unchanged five-game screen pixels, dynamic additions/removals, and
selected-game restoration were verified over pinned SSH.

The final measured records and component validation remain under ignored
`localdev/runtime-home/`. `localdev/latest-image` selects the validated complete
PRIVATE image. Updating the current device over Wi-Fi needs no reflash.

## Integrated near-lossless cache, 2026-11-09

The Wi-Fi update uses the shared background preparation path and parallel HC12
publication on the MP1. Three warm boots use Golden Sun selected, USB connected,
60 Hz and the same kernel, DTB and U-Boot. Initial migration/rebuilding is excluded.

| Measurement | Before | Integrated cache |
| --- | ---: | ---: |
| Three warm boots | 764 / 776 / 761 ms | 753 / 754 / 755 ms |
| Median first refresh | 764 ms | 754 ms |
| Saved Home | 751,908 bytes | 579,701 bytes |
| U-Boot saved-Home transfer | 35 ms | 28 ms |
| Linux saved-Home load/decode median | 4.663 ms | 4.376 ms |

The measured median improves by 10 ms. The saved Home shrinks by 172,207 bytes
(22.9%). Live screenshots preserve layout and differ by at most two RGB levels
below the animated status bar. Cards and metadata in the snapshot are exact.
Original artwork remains unchanged. The integrated library publication probe,
using the persistent prepared background, reports 16.7 ms background reuse,
649.6 ms compression and 5.64 MiB peak process RSS. This is one observed cached
publication, not a full scraper measurement or a preparation-time median.

The complete PRIVATE image matches the deployed launcher and new startup seed;
`./flash.sh` selects it through `localdev/latest-image`. Validation records and
screenshots remain under ignored `localdev/cache-near/`. Cold-power and fresh-card
timing remain separate qualification tasks.


### Composite startup scene

MPVIEW4 retains the bounded snapshot envelope and raw pixel allocation. The late publisher renders the selected theme's canonical Home through the same SDK/Clay interpreter and semantic model used live. It captures the saved typeface, icons and hint policy, then stores the exact complete image in native framebuffer order for one contiguous startup copy. MPVIEW1, MPVIEW2 and MPVIEW3 remain readable.

An optional `MPTVIEW1` header descriptor preserves theme/style identity and the selected console's stable key. The launcher holds tagged pixels across style and catalog initialization until the matching live scene completes layout. No SDK, Clay, theme parsing or asset loading runs through the second confirmed refresh. Appearance commits trigger asynchronous publication even while Settings stays open. Normal shutdown waits briefly for pending cache work; the critical battery path bypasses that wait.

The launcher runs `/usr/libexec/minpocket-library` from the `/usr` system image, mounted after the second refresh (`native/system-image.h`). Cache policy includes catalog selection, appearance values and bounded theme dependency metadata. Metadata-only changes update the slot even when the pixels remain equal. Publication retains CRC validation, atomic files, alternating slots and readback checks. A failed or interrupted update leaves the last valid slot usable. The cache is rebuildable and contains no game save writes.
