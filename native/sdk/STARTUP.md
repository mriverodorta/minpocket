# Optional startup capsules

The shared session can prepare an application's immutable executable dependencies while normal application storage starts. This optimization is optional. A valid durable checkpoint, installed application, input owner and real restored presentation remain mandatory. The application still controls its core, content, graphics and state restoration.

Version1 prepares all declared entries using bounded independent LZ4 blocks and up to four decoding workers. It overlaps reading and decoding, then hands immutable memory files to the application. It is not a compressed mounted filesystem or kernel demand paging. It does not promise a particular boot time.

## Build and declare a capsule

Build `scripts/pack-startup-cache.c` with the vendored LZ4 sources. Invoke it with application ID, exact application version, output filename, and one or more `label=source-file` arguments. For example:

```sh
cc -O2 scripts/pack-startup-cache.c native/vendor/lz4/lz4.c native/vendor/lz4/lz4hc.c -o pack-startup-cache
./pack-startup-cache org.example.demo 1.2.3 startup.mpsc engine=build/engine
```

The `.app` manifest declares `startup_cache.path`, a regular relative package path, and `startup_cache.files`, an object mapping each capsule label to the SHA-256 digest of its **uncompressed** original file. Generate that object from the exact inputs rather than manually copying digests:

```python
import hashlib
manifest['startup_cache'] = {
    'path': 'startup.mpsc',
    'files': {'engine': hashlib.sha256(open('build/engine', 'rb').read()).hexdigest()},
}
```

The installer validates capsule identity/version and publishes an optional acceleration copy to Data. The shared session selects the matching copy after a successful durable shutdown checkpoint. Application updates require a new version and matching capsule. Cache publication failure leaves installed-file operation available.

Writable Data is not an authority for executable identity. Before handoff, the runner checks each sealed memory file against SHA-256 digests in the root-owned installed manifest. It rejects stale identity, altered content, wrong lengths, missing entries and unsealed descriptors. Failed or missing acceleration data falls back to installed files.

Limits: eight entries, 64MiB per entry, 128MiB total uncompressed, 256MiB packed, 1MiB blocks, application ID up to39 characters, version up to63 characters. The installed manifest can impose stricter application-version limits. Labels contain identifier characters and never encode paths or commands.

## Consume through the SDK

Include `minpocket-startup-cache.h` and link the matching `libminpocket` API, symbol version `MINPOCKET_1_4`, available in SDK runtime `1.6.0-r1`. Dynamically linked applications must declare that SDK runtime minimum. A standalone launcher can also compile the SDK's `startup-cache.c` implementation with its associated source and license.

`mp_startup_cache_open(label)` returns a caller-owned descriptor at32 or higher with `FD_CLOEXEC`. It verifies the optional environment contract, sealed metadata, matching application identity/version, label and immutable file size. It returns `-1` and sets `errno` when unavailable, invalid or stale. Always retain the normal installed-file path.

The descriptor is suitable for reading or mapping. Applications which deliberately execute a dependency through `/proc/self/fd` must explicitly preserve its descriptor across exec. A consumer must not close the SDK or display descriptors while preparing that invocation. See `examples/startup.c` for a reader with ordinary-file fallback.

The runner reserves descriptor8 for sealed metadata and9–16 for immutable entry files. Applications should use the SDK API instead of depending on that numbering. Existing session3/4, direct DRM6 and volume7 remain unchanged. The opt-in `MP_APP_STARTUP_FD` environment variable appears only after runner validation.

`mp_startup_cache_inspect()` and `mp_startup_header_valid()` support packagers and the system runner. They validate structure, not executable authenticity by themselves. The runner's authoritative manifest digest checks are required before executable handoff.

## Lifecycle and recovery

Only an armed resume starts the cache worker. It parses cache bytes after dropping privileges and groups, with address-space/CPU limits and a bounded session timeout. The shared session owns descriptor transfer, focus and recovery. A failed cache never authorizes starting another application or interpreting another package's state.

Normal Home startup does not read the capsule. Background activation and Home catalog/artwork/style loading defer until real resume completion or fallback. Battery, input, settings and display protection remain active. Startup frequency leases respect the CPU policy maximum and expire or restore original floors on readiness, fallback or supervisor loss.

Measure restored state, input polling and completed game scanout separately from preparation refreshes. A cached image is not a restored running game.

## Managed launch ordering

The internal `MP_MANAGED_STORAGE_GATE` session build option protects managed application activation while application storage prepares shared temporary directories. It is enabled by default after native startup-storage qualification. Explicit0 retains the previous ordering for controlled rollback. Catalog visibility alone does not establish storage readiness.

In enabled builds, a new managed process or standby-resident activation waits for successful platform setup and a fresh successful catalog scan. Experimental selected-stage builds can start only the exact application/version validated by their child-bound selected stage. Unrelated background services wait for general setup. The existing runner still authenticates the package and its dependencies.

A resident startup that exits126 or127 before reporting readiness disables that resident generation. The session preserves an outstanding foreground request and retries through the normal cold application path. This also applies when child reaping precedes reading a queued readiness refusal. A refused background service stays closed until a foreground request; it does not repeatedly restart or initialize foreground graphics in the background. Manual Stop still cancels retry. Other exit statuses retain the existing restart policy, and a successful readiness report does not turn later unrelated failures into startup refusals.

A valid foreground launch can return success while the session retains one pending request. This means accepted, not already rendered. The session owns bounded application-ID and ROM copies, resolves the current installed version before release, and attempts the request once. A later accepted request replaces the earlier request. Unknown applications, invalid content and conflicting Power or input ownership retain errors. A resume checkpoint uses its separate canonical preclaim checks and does not enter this queue.

Root Back, a matching stop, Power, input capture, keyboard entry, the switcher or a successful later foreground focus cancel pending intent. The request expires after fifteen seconds and cannot replay afterward. Setup or launch failure uses the existing notification path. Already-running application focus remains available. Applications do not poll temporary-directory readiness or implement a separate input or startup workaround.

The shared session defers automatic service events, scheduled work and process restarts until general readiness. Root input, battery protection and system controls remain active during preparation. This ordering does not promise a boot-time improvement or change the SDK transport API.
