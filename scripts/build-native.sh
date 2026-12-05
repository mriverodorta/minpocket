#!/bin/sh
# Build every MinPocket userspace program and the SDK on a Linux host.
# Output: build/native/ (ignored). Nothing here starts the launcher or touches a device.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root"
case $(uname -s) in Linux) ;; *) echo 'Native builds require Linux.' >&2; exit 2;; esac
out=$(mkdir -p "${1:-build/native}" && cd "${1:-build/native}" && pwd)
compiler=${CC:-cc}
# The device builds against musl. glibc's fortified headers add warn_unused_result
# diagnostics that musl does not have; keep them visible but not fatal on hosts.
host_cflags="${CFLAGS:--O2} -Wno-error=unused-result"

# Application authentication is optional and never part of this repository.
if [ -n "${MP_SCREENSCRAPER_AUTH_FILE:-}" ]; then
 python3 scripts/screenscraper-auth.py check "$MP_SCREENSCRAPER_AUTH_FILE"
 export MP_SCREENSCRAPER_AUTH_FILE
fi

# The device recipes link plain -llua; Debian/Ubuntu ship it as lua5.4.
shim="$out/host-shim"
mkdir -p "$shim"
lua_libdir=$(pkg-config --variable=libdir lua5.4)
ln -sf "$lua_libdir/liblua5.4.so" "$shim/liblua.so"

# tinyalsa has no Debian/Ubuntu development package. Build the release that
# Buildroot 2025.02 pins (same archive checksum as package/tinyalsa/tinyalsa.hash).
tinyalsa="$out/host-tinyalsa"
if [ ! -f "$tinyalsa/lib/libtinyalsa.a" ]; then
 version=2.0.0
 checksum=573ae0b2d3480851c1d2a12503ead2beea27f92d44ed47b74b553ba947994ef1
 archive="$out/downloads/tinyalsa-$version.tar.gz"
 mkdir -p "$out/downloads"
 [ -s "$archive" ] || curl -fL --retry 3 "https://github.com/tinyalsa/tinyalsa/archive/v$version/tinyalsa-$version.tar.gz" -o "$archive"
 printf '%s  %s\n' "$checksum" "$archive" | sha256sum -c -
 rm -rf "$tinyalsa" && mkdir -p "$tinyalsa/src" "$tinyalsa/lib"
 tar -xzf "$archive" --strip-components=1 -C "$tinyalsa/src"
 cp -R "$tinyalsa/src/include" "$tinyalsa/include"
 cp "$tinyalsa/src/NOTICE" "$tinyalsa/NOTICE"
 for source in "$tinyalsa"/src/src/*.c; do
  "$compiler" -O2 -fPIC -I"$tinyalsa/include" -c "$source" -o "${source%.c}.o"
 done
 ar rcs "$tinyalsa/lib/libtinyalsa.a" "$tinyalsa"/src/src/*.o
fi

# Buildroot package recipes (launcher, app platform + SDK libraries, scraper).
make ${MAKE_KEEP_GOING:+-k} -f scripts/packages.mk BUILD="$out" TARGET_CC="$compiler" TINYALSA_DIR="$tinyalsa" \
 TARGET_CFLAGS="$host_cflags $(pkg-config --cflags lua5.4)" \
 TARGET_LDFLAGS="${LDFLAGS:-} -L$shim -L$tinyalsa/lib"

# SDK libraries, examples and the first-party apps built against them.
make -C native/sdk CC="$compiler" CFLAGS="$host_cflags" OUT="$out/sdk" all
# App binaries and their packaged .app bundles.
# musl declares accept4() by default; glibc needs _GNU_SOURCE.
make -C native/apps/file-manager OUT="$out/file-manager" SDK="$out/sdk" CC="$compiler" CFLAGS="$host_cflags -D_GNU_SOURCE=" \
 "$out/file-manager/File-Manager.app" "$out/file-manager/File-Transfers.app"
make -C native/apps/input-plus OUT="$out/input-plus" SDK="$out/sdk" CC="$compiler" CFLAGS="$host_cflags" "$out/input-plus/Input-Plus.app"
printf 'Native userspace and SDK built under %s\n' "$out"
