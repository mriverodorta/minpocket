# ScreenScraper application

ScreenScraper is an installed ZIP `.app` in **Apps**. Its frontend links the
shared `libminpocket.so.1` SDK and `libminpocket-ui.so.1` PocketKeys library.
Version 1.2.1 uses upstream Clay for its native layout. It uses the same manifest, dependency locks,
application account, and session lifecycle as other graphical `.app` bundles.
The qualified OS seeds it after the second refresh. A protected first-party
installation record permits its fixed credential worker; no manifest permission
grants generic apps that worker channel.

A activates the focused action. Start scraping opens a job; its primary action then pauses or resumes it.
B returns from a detail screen to the options list. B exits that list to the launcher without stopping the job.
During first-run setup, B cancels setup and returns to the launcher.
The global double-tap M switcher changes the foreground application. The shared status bar
shows download progress while a job runs and a warning indicator while paused.
Cancel job is available only while running or paused. It stops unfinished work; completed games and original artwork remain.
Finished, cancelled and failed jobs offer Start scraping without a cancellation action.

## Setup and options

The first-run Welcome screen accepts a ScreenScraper.fr username and password through
the shared SDK PocketKeys keyboard. Password input uses its password field type.
Test connection runs asynchronously. A successful check and save opens the options
list with Connected status. Rejected credentials or connection failures retain the
account screen and username; the user can correct the input and retry. Account
remains accessible from the options list. A saved account shows Saved after restart
until the worker tests it again.

The options list contains Scrape these games, Scrape these systems, Content settings,
Other settings, Account, and Start scraping or View job. Screens begin with task
headings, without an application-name or application-icon header. The approved
helper-copy removals remain absent. Switch position communicates state without
On/Off labels. Bottom-right button legends show available actions.

Game filters use a single selection within the selected systems:

- All games.
- No metadata.
- No game image.
- No game video.

Favorite games and Folders only remain visible but disabled pending library support.
Systems use multiple selection, Select all, and Select none. The worker supplies
recognized systems detected in the current catalog, not a fixed display catalog.
An empty or unavailable library shows its actual state without selection actions.

Content settings provide nine independent choices: Game names, Ratings, Other
metadata, Videos, Fanart, Screenshots, Title screen images, Box covers, and Box back
covers. Explicit row-to-flag mappings preserve the eight existing content flag
values. Fanart uses the new flag value 256. Fresh settings enable Game names,
Other metadata, Fanart, Screenshots, Title screen images, and Box covers. Settings
version 1 gains only Fanart while retaining every previous choice. Settings
version 2 preserves an explicitly disabled Fanart choice.

Other settings implement region, preferred language, automatic retries, retry delay,
hash search size limit, Replace existing files, hash searches, metadata-name
searches, and fallback regions. Accepted options persist in
`System/Settings/screenscraper-options.json` on the Data partition.

The remaining ES-DE reference options are backlog: actual-folder scraping,
interactive matching, automatic acceptance of single matches, per-file exclusions,
recursive folder exclusions, underscore conversion, and dot removal. Their
appearance in reference photos does not establish implementation.

Replace existing files is disabled by default. Existing originals and authored
text remain unless Replace existing files is enabled. Content choices control
which metadata and media the worker requests and publishes.

The worker reads the current catalog, not a compiled game list. Existing metadata
can identify a game with ScreenScraper `gameid` and `systemid`. Otherwise the worker
matches an indexed ROM by system, filename or metadata name, and file size.
Hash search adds CRC32 only when enabled and within the selected size limit.
It does not unpack archives, calculate CHD internal hashes, or automatically accept ambiguous title
matches. Unsupported or unmatched games remain unchanged and count as not updated.

Metadata uses the selected region and language, defaulting to US and English.
Artwork prefers the selected region. Enabled fallback considers worldwide and
European variants before other available regions. Originals remain in `Library/Media/ID/`.

Backgrounds prefer Fanart, then a title screen image, then a front box cover.
Missing Fanart, including an HTTP 404 response, uses the next available fallback.
Screenshots supply carousel artwork independently and never become backgrounds.
A Fanart-only update preserves an existing prepared screenshot when its original
is unavailable. Missing background artwork leaves the plain theme background.

The framework prepares screen backgrounds and normal/selected carousel caches on
the device, using the existing quality-60 preprocessing and parallel LZ4 level 12.
Card source dimensions are bounded to their maximum presentation size. Artwork
revision 3 uses the shared native adaptive palette quantizer for up to 256 colors.
Existing images with at most 256 colors remain exact. High-color images use
variance-based RGB partitioning with full eight-bit channel histograms. The
quantizer retains RGB if mean squared error exceeds 40 per eight-bit channel
(approximately 32.1 dB PSNR), allocation fails, or indexed storage would be larger.
The source pixels remain available for this fallback. No dithering changes pixel
art edges. Original downloaded files remain unchanged.

Pixel identities hash the actual decoded stored pixels. Quantization therefore
invalidates old full-color prepared derivatives. Representation-only conversion
keeps the same identity. Existing completed records rebuild derived artwork on
the next job, reusing saved metadata and originals. Background source policy 2
invalidates older prepared backgrounds that used the previous source order.
The next artwork job rebuilds them from cached originals where possible. This
policy revision is separate from artwork format revision 3. Cache-only checks
and rebuilds work offline without reading account credentials or contacting the API. Cache
reuse checks the selected content. Metadata-only work does not require unselected
image files or an account check when the matching provider record is cached.

Prepared Home artwork is named by its pixel identities (`Library/Assets/ss3-<card><background>.{card,background}.mps`),
so new artwork gets new files and the catalog record moves to them. Since 1.6.1 (T122) every job end, also a
cancelled one, removes the `ss3-*` files that no catalog record references, under the library index lock
(`ss_sweep_assets`, logged as `assets-removed count=N`). Imported assets with other names are left alone.
Cached originals can rebuild prepared assets offline. Replace existing files
disables this offline reuse. The worker validates the account only when a game
needs network data. An explicit offline policy blocks HTTP during cached rebuilds. Revisioned immutable asset
names preserve old assets during migration. Quantization runs in the application's
worker, under the existing session resource limits, never during first-frame boot.
Metadata and catalog publication use temporary files, file synchronization, and atomic
rename. The catalog lock preserves unrelated entries during concurrent indexing.

## Account and API behavior

The trusted worker reads `System/Settings/screenscraper.json` on the Data partition:

```json
{"user":"YOUR_ACCOUNT","password":"YOUR_PASSWORD"}
```

This file must remain private and root-owned. The account wizard sends user-entered
credentials to the trusted worker for a server check before an atomic save. Failed
checks do not replace the saved account. The UI holds user-entered secrets
transiently, clears submitted password buffers, and never receives the stored
password from the worker. Status packets return the username and account state.
Personal account credentials never enter the boot image or application bundle.

Application developer credentials use explicit optional build-time auth
configuration through `MP_SCREENSCRAPER_AUTH_FILE`. An unconfigured build cannot
perform live API requests. This configuration supplies application credentials,
not the user account. Obfuscation discourages casual extraction; distributed application
credentials cannot be kept secret from the device owner. Debug credentials and
force/debug API parameters are never included in normal scraping.

HTTPS verifies the certificate chain and hostname. Redirects remain HTTPS on
ScreenScraper domains. Requests run sequentially with at least one second between
starts, respecting a lower reported per-minute allowance. HTTP 429 pauses for a
minute; daily quota responses pause until the next UTC day. Authentication failures
stop the job. Completed matching records and originals avoid repeat downloads.
Request URLs and stored passwords never enter the UI, IPC status, or logs.
Only account-test requests carry a user-entered password toward the worker.

## Late loading and process boundaries

No scraper process or image/TLS decoder starts during boot. The application opens
only after the existing session manager starts after the second confirmed frame.
The UI runs with its session UID. A fixed-command socket on descriptor 5 connects
it to a trusted root worker. The worker mediates catalog, artwork and credential
access; it never returns stored passwords to the UI. Protocol version 2 carries
account tests, options and detected-system summaries. The client and worker must
update together; an incompatible status packet ends the UI session with an update
notice. Both processes share the same application cgroup, including background CPU, memory, process and SD I/O limits.
If the worker exits unexpectedly, the UI also exits. The session manager restores
the launcher and removes remaining descendants. Opening ScreenScraper creates a
fresh worker. The ordinary session manager retains input, rendering, audio, recovery
and watchdog ownership. This is trusted native software, not a general untrusted-code sandbox.

Scraper.app holds the UI (`app`) and the trusted worker (`worker`), packed by
`production/pack-system-apps.py`. Both link the shared libraries of the `/usr`
system image (curl, mbedTLS, PNG, JPEG, JSON-C, zlib in `/usr/lib`; one copy each).
When the verified system Scraper starts, appctl runs `APP_ROOT/worker` directly
(`scraper/bootstrap.c`). The worker uses the system CA store
`/etc/ssl/certs/ca-certificates.crt` (provided by `/usr/share/ca-certificates`).

The `/usr` system image (`production/pack-system-image.py`, `native/system-image.h`)
carries Scraper.app in `share/minpocket/system-apps` with `system.json`; appctl
seeds it into the app store as a built-in package. See `production/RUNTIME-LIBRARY.md`.

## Validation

Run `sh native/scraper/check.sh OUTPUT_DIRECTORY` on Linux with the curl, mbedTLS,
JSON-C, PNG, JPEG and zlib development packages installed. No account or network
request is required by these tests.

`native/tests/scraper-input.c` runs the actual frontend loop with the shared
PocketKeys implementation and a simulated asynchronous event source. It checks
short presses after idle waits, releases queued during redraws or behind frame
acknowledgements, intentional navigation repeats, and intentional accent holds.
It also checks that keyboard navigation does not change the underlying account
selection. ScreenScraper attaches PocketKeys to its SDK client and supplies an
accept callback. The SDK captures keyboard button events, timestamps them when
delivered, drains releases before hold timers, manages the clipboard, and paints
the keyboard. ScreenScraper handles only the generic modal-redraw event while
text entry is active. The PocketKeys hold thresholds remain unchanged.

System discovery and job selection use the indexed library, then verify each ROM
through the safe file opener. Empty-ROM artwork examples, missing files, directories
and symlink escapes do not count as installed games or enter scrape jobs. The
scraper does not use preset counts. New files enter the catalog through the normal
library refresh. Existing artwork-only records remain intact for their original uses.

`native/tests/scraper.c` uses synthetic images and catalogs. It checks URL policy,
credential redaction, English preference, safe ROM access, cancellation, atomic
catalog updates, image decoding, exact and quantized palette storage, the 256/257-color
boundary, deterministic output, quality rejection, RGB fallback, and cache preparation.
Solid-color fixtures check Fanart/title-screen/box-cover background priority,
mocked Fanart HTTP 404 fallback, plain backgrounds, separate screenshot pixels,
and retained screenshot identity during Fanart-only updates. Options tests check
legacy migration and preserved version-2 choices. Session and activity tests cover
global input, foreground ownership, background policy and tray state.

`native/tests/scraper-account.c` checks mocked account success, rejection, malformed
responses, pacing, persistence and redaction. These checks do not establish a live
ScreenScraper account connection.

Compile `native/scraper/preview.c` with `native/scraper/ui.c`,
`native/scraper/view.c`, `native/font.c` and `native/ui.c` for native render and
state tests. These tests cover account transitions, secret clearing, filters,
system and content selection, unavailable legends, empty and long states,
terminal-job actions and completion-message treatment. Fanart checks cover its
independent switch, all nine content rows, and navigation to the final row.
The synthetic 960×720 captures omit the compositor-owned global tray and do not
show the PocketKeys overlay itself.

`native/tests/scraper-ipc.c` exercises the paired AArch64 worker in an isolated
Linux filesystem. It creates `/media/Data` fixtures and must not run against a
personal Data mount. Its arguments are the target dynamic loader, target library
directory and worker executable. It checks real IPC, detected systems, saved
options, no-match handling, missing-account rejection, cached job completion and
restart persistence without network requests.

The 2026-11-20 first-version checks covered mocked account responses, native renders
and paired AArch64 IPC. The subsequent Fanart checks use synthetic artwork and
mocked responses. No live account connection, device deployment or hardware
qualification occurred in this task. Private test logs, package records and
screenshots remain outside the public source export.

## Service diagnostics and artwork thread

The job thread requests a 1 MiB stack. The musl default stack was insufficient
for nested artwork conversion and cache preparation. Target tests must exercise
the complete PNG/JPEG pipeline on the actual worker thread, not only call image
functions on a host main thread. `native/tests/scraper-artwork-ipc.c` uses a
synthetic cached PNG/JPEG game in an isolated target filesystem and checks a
completed job, repeated cached job, configured stack and clean service shutdown.

The worker appends numeric commands, fixed stage names, artwork phases, game IDs,
thread stack size and shutdown state to `System/Diagnostics/screenscraper.log`.
At worker startup, a file above 512 KiB rotates to `screenscraper.log.1`. Fatal
signals use an alternate signal stack and append the signal and execution/stack
addresses. Usernames, passwords, request URLs and query parameters are excluded.
`native/tests/scraper-diagnostics.c` checks fatal logging and excludes synthetic
request credentials without network access. Both target fixtures refuse an
existing `/media/Data` and must never run on a personal Data mount.

A closed service connection produces a service-stopped notification and app-log
entry. Only an actual protocol version difference produces the matching-version
warning. Invalid packets produce an unexpected-response notification.

## Paired package build

Run `sh production/build-scraper.sh BASE_PLATFORM_BUNDLE OUTPUT_DIRECTORY` against
the existing `platform.mpb` and SDK. The script builds the client and worker,
replaces them inside Scraper.app (keeping its `lib/`, after checking every needed
library is present) and produces the updated `scraper.app` and `platform.mpb`.
Bump the version in `production/pack-system-apps.py` for every change. Since 1.6.0 (T075) the app ID is `org.minpocket.scraper` and the package file is
`org.minpocket.scraper.app`; installing it retires the old `scraper` app and moves its state (`appctl`). Set `MP_SCREENSCRAPER_AUTH_FILE` explicitly when application API
credentials are required. Never use that file to embed a user account.

Protocol 2 requires both the 1.2.4 client and its matching worker. A frontend-only
update is not compatible. Building the package does not qualify hardware or
authorize device deployment or public export.
