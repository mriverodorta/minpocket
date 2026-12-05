# Shared libraries and runtimes

Status: version 1 support plan. The [implemented foundation](IMPLEMENTATION.md) provides the base contract, shared shell, custom runtime installation, and the [graphical SDK](../../sdk/README.md). Separate initial packs provide the SDK, Python 3.12 with ctypes, Lua 5.4, Lua bindings, libffi, zlib, and GCC support. The broader catalog below remains a support plan; see the SDK document for the qualified subset.

## Runtime model

Apps declare named runtime ABI generations in `manifest.json`. The installer resolves exact compatible releases and stores one copy of each required component release in ext4 application storage. Apps using that release share its files. A runtime pack is a coherent component or interpreter environment, not an entire distribution.

The OS provides the existing musl loader/libc. All other new app runtime files stay outside the initial boot FIT and initramfs. Activation, command links, runtime scans, services, and application storage mounting happen after the second confirmed refresh. A runtime installation does not start a daemon or interpreter. Apps remain independently distributed ZIP `.app` files.

Use the same pinned Buildroot source and toolchain baseline to produce the target runtime artifacts and developer sysroot. Buildroot does not supply a target binary-package manager; MinPocket must implement only the runtime installation, lock, and lifecycle rules specified here. Do not add `apk`, `apt`, an Alpine rootfs, or a chroot as an implicit dependency.

## Initial catalog

Every row is a **planned** ABI-1 runtime. `base` and `shell` are the initial system offering; other packs install only when needed. Native packs come first, interpreter packs follow, and the `sdl2` pack remains unavailable until its backend passes integration tests. The installer already accepts `sdl2-v1` apps that require it.

| Runtime ID | Public contents | Dependencies and boundaries |
|---|---|---|
| `base` | Existing OS musl loader/libc contract, CPU/kernel feature baseline, standard application environment | Required platform declaration. No duplicate libc in app storage. Freeze actual loader/toolchain details at qualification. |
| `shell` | BusyBox `sh` and the documented applets below | `base`; no Bash or general GNU compatibility promise. Activate `/bin/sh` only after the display boundary. |
| `cxx` | Matching `libstdc++.so.6` and `libgcc_s.so.1` | `base`; publish compiler version and exported C++ symbol versions. No compiler on the device. |
| `compression` | zlib, LZ4, Zstandard shared libraries | `base`; other packs reference this component rather than carrying another copy. CLI compression tools are not implicit. |
| `certificates` | Shared CA trust bundle | `base`; one trust bundle for all compatible TLS consumers, with explicit updates and no private account material. |
| `network` | libcurl, its mbedTLS provider, JSON-C | `base`, `certificates`, required compression dependencies; provide validated HTTPS and DNS behavior. No Wi-Fi reconfiguration or credential access. |
| `images` | libpng, libjpeg-turbo's JPEG API, libwebp | `base`, `compression`; these decode ordinary artwork. They do not replace the launcher's prepared cache or add AVIF. |
| `database` | SQLite shared library | `base`; publish enabled SQLite features. CLI `sqlite3` is not implicit. |
| `fonts` | FreeType and HarfBuzz | `base`, `compression`, validated transitive dependencies; fonts and their licenses remain separate assets. Does not change the launcher font. |
| `sdl2` | SDL2 and MinPocket display/input/audio backend | `base`, integration ABI; software 2D rendering first. GPU APIs, SDL_image, SDL_ttf, and SDL_mixer are not implicit. |
| `python3.12` | CPython 3.12 interpreter, standard library, validated native stdlib modules, venv/ensurepip support | `base`, `compression`, `database`, `openssl3`, required libffi; native modules must match this Python minor/ABI. |
| `openssl3` | OpenSSL 3 shared libraries and the modules required by the qualified Python build | `base`, `certificates`. Separate provider from curl's mbedTLS. |
| `lua5.4` | Lua 5.4 interpreter, standard library, shared liblua | `base`; LuaJIT and Lua 5.1/5.3 modules are not interchangeable. |

Profiles may share transitive components. For example, `network` and `images` must resolve the same `compression` release when their compatibility constraints permit it. Python TLS and curl share `certificates` without forcing Python apps to install curl. Factor libffi into its own component when another pack needs it. Implementation must publish the exact resolved component graph, including provider dependencies omitted from this summary table.

This is a support commitment for the implementation plan, not a request to preload all packs or include them in every image. Avoid a large universal runtime. A release must advertise only packs that actually exist and have passed qualification; unavailable planned packs produce an explicit missing-runtime result.

## Source baseline and release policy

The checked-in builder pins Buildroot **2025.02.19**. Its local source archive currently declares these candidate versions:

| Component | Candidate source version |
|---|---|
| musl | 1.2.6 |
| BusyBox | 1.37.0 |
| SDL2 | 2.30.12 |
| CPython | 3.12.15 |
| Lua | 5.4.8 when selecting the 5.4 branch |
| libcurl / mbedTLS / JSON-C | 8.22.0 / 3.6.7 / 0.18 |
| zlib / LZ4 / Zstandard | 1.3.2 / 1.10.0 / 1.5.7 |
| libpng / libjpeg-turbo / libwebp | 1.6.59 / 2.1.5 / 1.5.0 |
| SQLite | 3.50.4 |
| FreeType / HarfBuzz / libffi | 2.13.3 / 10.3.0 / 3.4.6 |

These are archive observations, not a vulnerability review, a declaration of the newest upstream versions, or a deployed runtime inventory. Determine the actual GCC/libstdc++, OpenSSL, feature flags, source hashes, patches, SONAMEs, and minimum symbol versions from the selected build before releasing ABI 1. Do not invent those values in developer examples.

Update source patch levels for security and correctness before qualification. Record actual upstream versions separately from MinPocket ABI generation and immutable artifact release ID. A compatible patch update may remain ABI 1; an incompatible interface requires a new ABI or runtime ID. Python minor changes use a new ID such as `python3.13`, not a silent replacement of `python3.12`.

## Shell contract

Provide the following initial BusyBox command set, subject to explicit build configuration and command-level qualification:

```text
sh env test [ printf echo pwd true false
cat head tail wc cut tr sort uniq grep sed awk find xargs
ls stat readlink realpath basename dirname
mkdir rmdir cp mv rm ln chmod touch mktemp
date sleep timeout kill ps id uname du df
sha256sum tar gzip gunzip
```

Shell builtins may supply some names. Publish supported flags, UTF-8/path behavior, and any BusyBox deviations. Do not promise `bash`, GNU `sed`/`awk`, `curl`, Python, `jq`, a compiler, package managers, privileged mount tools, or arbitrary administration merely because `sh` exists. `network` supplies libcurl; provide the curl CLI only if the corresponding pack explicitly lists it. A later `tools` pack may add tested utilities without changing the shell ABI.

## Dependency declarations and locks

An app requests ABI families, for example:

```json
"requires": {"base": 1, "cxx": 1, "images": 1, "sdl2": 1}
```

The installation lock records the app archive digest, app version, platform ABI, runtime IDs, runtime ABI generations, exact artifact releases, artifact digests, resolved dependency edges, loader/library paths, feature sets, and integration protocol versions. Build runtime artifacts reproducibly where practical, and ship licenses, source references, and required corresponding-source offers.

Resolve the complete graph during installation/update. Reject incompatible SONAME providers or feature requirements before launching the application. Never resolve `latest`, install packages, or contact a repository during ordinary app launch. Offline installation accepts explicit runtime archives plus their metadata. Hashes detect accidental changes; authenticated repositories additionally require a trusted signature chain. Do not introduce publisher authentication through hashes alone.

Use one administrative writer for the registry, install staging, storage growth, and garbage collection. Pin all component releases for installed apps, the retained rollback version, and running sessions. Never overwrite active runtime files. Install an update beside its predecessor, validate it, and activate the new lock at the next launch. Remove a previous release only when no reference needs it.

The usual result is one copy of a compatible library/interpreter across many apps. Multiple incompatible ABI families, retained rollback versions, and genuinely private dependencies may coexist. Do not promise zero duplication across incompatible versions. Automatic security updates must respect those references; outdated dependencies should be reported without breaking a working app or silently mutating a running process.

## Loader and language behavior

- Execute native entries normally. The `PT_INTERP` path uses the OS musl loader. Do not mix a second libc into `LD_LIBRARY_PATH`.
- Construct per-process library paths from the resolved runtime closure and any declared private `lib/` directory. Do not expose every installed pack globally.
- Private dependencies may serve software outside the catalog. A conflicting same-SONAME private library requires an explicit, validated private dependency closure; it must not accidentally replace a shared provider. Use `$ORIGIN`-relative RUNPATH where supported and test actual musl lookup behavior.
- Keep library directories root-owned. Remove ambient preload/library variables before constructing the application environment. This protects the runner's contract; it does not sandbox app-owned code.
- The developer sysroot exposes headers, link libraries, pkg-config metadata, feature flags, and a runtime compatibility report. Host build tools do not belong in target packs.
- Python apps share the interpreter and standard library. Use per-app environments for application-specific packages; recreate venvs on the device rather than copying Mac/desktop environments. Do not share one mutable global `site-packages` directory.
- Offline wheels/native extensions must target AArch64 musl, the selected Python ABI, and available libraries. Do not run `pip install` during normal launch. Resolve/download packages during explicit installation instead.
- Widely reused Python packages may later become separately versioned components. Avoid an automatic global PyPI deduplication system in ABI 1.
- Lua apps share the interpreter/library. Keep application-specific modules separate and resolve `LUA_PATH`/`LUA_CPATH` for that app. Do not assume modules for another Lua ABI work.
- C and C++ use the native toolchain contract. Rust and Go programs use compatible native executables or their private dependencies; no global Rust/Go interpreter runtime is required. Include `cxx`/unwinder or other components when the actual binary requires them.
- glibc binaries run only through the shared `glibc` runtime (one Debian glibc 2.36 closure mounted at `/usr/lib/glibc`; declare `glibc: 1` and start through its loader, see `../../GLIBC-RUNTIME.md`). A musl target does not otherwise run glibc binaries. .NET, Java, Node.js, browser engines, FFmpeg, SDL3, and a full GPU stack remain future explicit targets, not implied support.

mbedTLS and OpenSSL provide different APIs. They are not interchangeable copies of the same library. Keep curl's existing mbedTLS dependency until a tested migration justifies a change. Python TLS may require an additional OpenSSL provider; disclose its actual disk and RAM cost. Never remove certificate validation to reduce runtime size.

## Resource behavior and qualification

Installed files consume SD space. Mapping or loading shared code can reuse file-backed pages between processes, but each app still has private allocations, stacks, interpreter objects, and writable data. Measure PSS and system cache as well as RSS; adding RSS values alone can double-count shared pages. Deleting cache files does not directly describe live memory use.

Packs remain dormant until requested. BusyBox and libraries do not need resident services. A runtime installation must not add boot-time polling, a package-index scan before display, a compiler process, or background update checks. Python and Lua start only when an app or an explicitly enabled job needs them.

Before advertising any pack, qualify native linkage, actual exported symbols, safe file paths, non-ASCII filenames, offline launch, compatible private dependencies, two apps sharing one release, incompatible releases side by side, update/rollback during a running app, disk-full recovery, exit logging, CPU idling, and the complete boot boundary. For SDL, additionally qualify app switching, held controller buttons, global gestures, audio focus/mixing, crash recovery, and first usable frame. For Python, qualify SSL certificates/DNS, venv relocation rules, sqlite3, ctypes, subprocess, and native-extension loading.

Do not claim measured overhead until a real artifact exists. Preserve the existing boot baseline and report the separate costs of kernel support, runtime archive storage, deferred readiness, installation, first launch, cached launch, memory, and idle CPU.

## References

- Local source baseline: `production/build.sh` and the pinned Buildroot archive's `package/*/*.mk` files.
- [Buildroot scope and binary-package limitations](https://buildroot.org/downloads/manual/manual.html#faq-no-binary-packages)
- [BusyBox utility selection and behavior](https://busybox.net/about.html)
- [SDL2 backend implementation](https://wiki.libsdl.org/SDL2/README/porting)
- [Python virtual environments](https://docs.python.org/3.12/library/venv.html)
- [Linux executable loading](https://man7.org/linux/man-pages/man2/execve.2.html)
