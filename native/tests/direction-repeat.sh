#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root"
out=${1:-build/tests/direction-repeat}
mkdir -p "$out"
compiler=${CC:-cc}
"$compiler" ${CFLAGS:--O1 -g} -pthread -fsanitize=address,undefined -Wall -Wextra -Werror -Wno-misleading-indentation -Inative \
 native/tests/direction-repeat.c native/home-view.c native/home.c native/home-layout-default.c \
 native/sdk/client.c native/sdk/transport.c native/sdk/theme.c native/sdk/ui/*.c native/sdk/keyboard/*.c \
 native/scene.c native/font.c native/ui.c native/style.c native/theme-default.c \
 native/asset-cache.c native/asset-codec.c native/vendor/lz4/lz4.c native/vendor/lz4/lz4hc.c \
 native/vendor/near-lossless/near-lossless.c -lm -o "$out/check"
"$out/check"
