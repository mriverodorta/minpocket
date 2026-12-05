#!/bin/sh
# Run in the Linux builder with a pinned libwebp reference SDK at /webp.
# Private research images are optional and are never required by default.
set -eu
cd /minpocket
reference=${WEBP_REFERENCE_PREFIX:-/webp}
test -s "$reference/lib/libwebp.a"
codec='native/asset-codec.c native/vendor/lz4/lz4.c native/vendor/lz4/lz4hc.c native/vendor/near-lossless/near-lossless.c'
gcc -O1 -g -fsanitize=address,undefined -pthread -Wall -Wextra -Werror -Inative -I"$reference/include" native/tests/cache-codec.c $codec "$reference/lib/libwebp.a" "$reference/lib/libsharpyuv.a" -Wl,--wrap=pthread_create -lm -o /out/test-codec
if [ "${MP_RESEARCH_FIXTURES:-0}" = 1 ]; then
 ASAN_OPTIONS=detect_leaks=1 /out/test-codec --research-fixtures
else
 ASAN_OPTIONS=detect_leaks=1 /out/test-codec
fi
gcc -O1 -g -fsanitize=address,undefined -pthread -Wall -Wextra -Werror -Inative native/tests/asset-cache.c native/asset-cache.c $codec -o /out/test-assets
ASAN_OPTIONS=detect_leaks=1 /out/test-assets
