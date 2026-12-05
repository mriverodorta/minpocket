#!/bin/sh
# Store prune keeps versions a running process uses and finishes the prune later (tests/store-prune-in-use.c);
# a runtime install re-pins its dependents (tests/store-runtime-repin.c); a renamed app retires its old ID
# (tests/store-rename.c).
# Runs inside the production builder with the Buildroot volume:
#   docker run --rm --network none -v minpocket-buildroot-2025.02.19:/work:ro -v "$PWD/native:/n:ro" \
#     minpocket-production-builder:2025.02.19 sh /n/apps/platform/check-store-prune.sh
set -eu
N=${N:-/n}; H=${MP_BUILDROOT_HOST:-/work/output/host}; S=$H/aarch64-buildroot-linux-musl/sysroot
out=$(mktemp -d)
"$H/bin/aarch64-buildroot-linux-musl-gcc" -O1 -g -Wall -Wextra -Werror -Wno-misleading-indentation -Wno-format-truncation \
  -DMP_TMP_FIXTURE_STORE="\"$out/store\"" -I"$N" "$N/tests/store-prune-in-use.c" \
  "$N/apps/platform/platform-common.c" "$N/apps/platform/platform-libs.c" "$N/cache-slot.c" \
  "$N/apps/platform/runtime-image-declaration.c" "$N/apps/platform/runtime-image-producer.c" \
  "$N/sdk/startup-cache.c" "$N/sdk/runtime-image.c" -o "$out/probe" -ljson-c
"$S/lib/ld-musl-aarch64.so.1" --library-path "$S/usr/lib:$S/lib" "$out/probe"
# T115: a runtime install re-pins apps, rollbacks and dependent runtimes (tests/store-runtime-repin.c).
"$H/bin/aarch64-buildroot-linux-musl-gcc" -O1 -g -Wall -Wextra -Werror -Wno-misleading-indentation -Wno-format-truncation \
  -DMP_TMP_FIXTURE_STORE="\"$out/repin-store\"" -I"$N" "$N/tests/store-runtime-repin.c" \
  "$N/apps/platform/platform-common.c" "$N/apps/platform/platform-libs.c" "$N/cache-slot.c" \
  "$N/apps/platform/runtime-image-declaration.c" "$N/apps/platform/runtime-image-producer.c" \
  "$N/sdk/startup-cache.c" "$N/sdk/runtime-image.c" -o "$out/repin" -ljson-c
"$S/lib/ld-musl-aarch64.so.1" --library-path "$S/usr/lib:$S/lib" "$out/repin"
# T075: installing org.minpocket.scraper retires the old "scraper" app and moves its state (tests/store-rename.c).
"$H/bin/aarch64-buildroot-linux-musl-gcc" -O1 -g -Wall -Wextra -Werror -Wno-misleading-indentation -Wno-format-truncation \
  -DMP_TMP_FIXTURE_STORE="\"$out/rename-store\"" -DMP_APP_DATA_ROOT="\"$out/rename-data\"" -I"$N" "$N/tests/store-rename.c" \
  "$N/apps/platform/platform-common.c" "$N/apps/platform/platform-libs.c" "$N/cache-slot.c" \
  "$N/apps/platform/runtime-image-declaration.c" "$N/apps/platform/runtime-image-producer.c" \
  "$N/sdk/startup-cache.c" "$N/sdk/runtime-image.c" -o "$out/rename" -ljson-c
"$S/lib/ld-musl-aarch64.so.1" --library-path "$S/usr/lib:$S/lib" "$out/rename"
rm -rf "$out"
