#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
out="$root/localdev/fit-reader"
mkdir -p "$out"
docker run --rm --network none \
  -v mp1-launchpad-kernel731:/cache:ro -v "$root:/minpocket:ro" -v "$out:/out" \
  minpocket-production-builder:2025.02.19 sh -ec '
  fdt=/cache/sources/u-boot-2026.10/scripts/dtc/libfdt
  gcc -std=gnu11 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-unused-parameter \
    -I/minpocket/boot/tests/include -I"$fdt" /minpocket/boot/tests/loader.c \
    "$fdt/fdt.c" "$fdt/fdt_ro.c" "$fdt/fdt_rw.c" "$fdt/fdt_sw.c" \
    "$fdt/fdt_wip.c" "$fdt/fdt_empty_tree.c" "$fdt/fdt_check.c" \
    -o /out/test-loader
  /out/test-loader
  '
