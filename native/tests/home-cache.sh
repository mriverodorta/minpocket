#!/bin/sh
# Run in an isolated Linux builder. Tests use synthetic data only.
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
out=${MP_TEST_OUT:-/tmp/minpocket-home-cache-tests}
mkdir -p "$out" /usr/share/minpocket-themes
cp "$root/native/themes/0.mpl" /usr/share/minpocket-themes/0.mpl
make -s -C "$root/native/sdk" OUT="$out/sdk" CFLAGS=-O2 ui
cc -O2 -Wall -Wextra -Werror "$root/native/tests/home-cache-policy.c" -o "$out/policy"
"$out/policy"
cc -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections -Wall -Wextra -Werror -Wno-misleading-indentation -I"$root/native" "$root/native/tests/home-cache-header.c" "$root/native/runtime-home.c" "$root/native/vendor/lz4/lz4.c" -pthread -o "$out/header"
"$out/header"
cc -O2 -ffunction-sections -fdata-sections -Wl,--gc-sections -pthread -Wall -Wextra -Werror -Wno-misleading-indentation -I"$root/native" \
 "$root/native/tests/home-cache-handoff.c" "$root/native/home-view.c" "$root/native/home.c" "$root/native/home-layout-default.c" "$root/native/game-art.c" "$root/native/scene.c" "$root/native/ui.c" "$root/native/style.c" "$root/native/theme-default.c" "$root/native/asset-cache.c" \
 -L"$out/sdk" -Wl,-rpath,"$out/sdk" -lminpocket-ui -lminpocket -lm -o "$out/handoff"
"$out/handoff"
