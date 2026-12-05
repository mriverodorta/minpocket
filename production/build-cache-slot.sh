#!/bin/sh
# Build a cache slot image (todo 1.6): a read-only EROFS-LZ4 filesystem for the raw `cache_a` /
# `cache_b` partitions (256 MiB each, layout v2). Contents today: the shared graphics runtime
# (libmali, libdrm and the GPU compositor) at /graphics/<release>/; glibc is the separate shared runtime
# mounted at /usr/lib/glibc (native/GLIBC-RUNTIME.md) and is never staged here.
# Usage: production/build-cache-slot.sh GRAPHICS_RUNTIME OUTPUT_DIRECTORY
# The Buildroot volume must contain host mkfs.erofs (BR2_PACKAGE_HOST_EROFS_UTILS, built by build.sh).
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
test "$#" = 2 || { echo 'Usage: production/build-cache-slot.sh GRAPHICS_RUNTIME OUTPUT_DIRECTORY' >&2; exit 2; }
runtime=$(cd "$(dirname -- "$1")" && pwd)/$(basename -- "$1")
mkdir -p "$2"
out=$(cd "$2" && pwd)
docker run --rm --network none -v minpocket-buildroot-2025.02.19:/work:ro \
    -v "$root:/minpocket:ro" -v "$runtime:/in/graphics.runtime:ro" -v "$out:/out" \
    minpocket-production-builder:2025.02.19 sh -ec '
mkfs=/work/output/host/bin/mkfs.erofs
test -x "$mkfs"
stage=$(mktemp -d)
python3 /minpocket/production/stage-cache-slot.py /in/graphics.runtime "$stage"
rm -f /out/cache-slot.erofs
# Fixed UUID and timestamps keep the image reproducible. 64 KiB physical clusters balance ratio
# against read amplification for lazily loaded libraries.
"$mkfs" -zlz4hc,12 -C65536 --all-root -T0 -U 6d696e70-6f63-6b65-7463-616368650001 \
    /out/cache-slot.erofs "$stage" > /out/mkfs.log
size=$(stat -c %s /out/cache-slot.erofs)
test "$size" -le $((256 * 1024 * 1024))
sha256sum /out/cache-slot.erofs | cut -c1-64 > /out/cache-slot.sha256
cp "$stage/slot.json" /out/slot.json
echo "cache slot $size bytes $(cat /out/cache-slot.sha256)"
'
