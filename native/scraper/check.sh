#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root"
case $(uname -s) in Linux) ;; *) echo 'Scraper checks require Linux.' >&2; exit 2;; esac
out=${1:-build/tests/scraper}
mkdir -p "$out"
fixture=$(mktemp -d /tmp/minpocket-scraper-check.XXXXXXXX)
trap 'rm -rf -- "$fixture"' EXIT HUP INT TERM
compiler=${CC:-cc}
# The Scraper app links the shared SDK libraries (production/package/minpocket-scraper); the test does the same.
sdk_out=$(CDPATH= cd -- "$out" && pwd)/sdk
make -s -C native/sdk CC="$compiler" OUT="$sdk_out" "$sdk_out/libminpocket-ui.so.1"
"$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined \
 -Wall -Wextra -Werror -Wno-misleading-indentation -pthread -Inative \
 native/tests/scraper-input.c native/scraper/ui.c \
 -L"$sdk_out" -l:libminpocket-ui.so.1 -l:libminpocket.so.1 -lm -o "$out/scraper-input"
ASAN_OPTIONS=detect_leaks=1 LD_LIBRARY_PATH="$sdk_out" "$out/scraper-input"
"$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -pthread \
 -Wall -Wextra -Werror -Wno-misleading-indentation -DSS_ROOT="\"$fixture\"" -Inative \
 native/tests/scraper.c native/scraper/options.c native/scraper/store.c native/scraper/http.c native/scraper/account.c native/scraper/image.c native/screenscraper-auth.c \
 native/asset-cache.c native/asset-codec.c native/asset-palette.c native/vendor/near-lossless/near-lossless.c \
 native/vendor/lz4/lz4.c native/vendor/lz4/lz4hc.c native/home-layout-default.c native/theme-default.c \
 -Wl,--wrap=ss_fetch -L"$sdk_out" -l:libminpocket.so.1 -lcurl -lmbedcrypto -ljson-c -lpng -ljpeg -lz -o "$out/scraper"
ASAN_OPTIONS=detect_leaks=1 LD_LIBRARY_PATH="$sdk_out" "$out/scraper"
"$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -pthread \
 -Wall -Wextra -Werror -Inative native/tests/palette.c native/asset-palette.c \
 native/asset-codec.c native/vendor/lz4/lz4.c native/vendor/lz4/lz4hc.c -o "$out/palette"
ASAN_OPTIONS=detect_leaks=1 "$out/palette"
account_fixture=$(mktemp -d /tmp/minpocket-scraper-account.XXXXXXXX)
trap 'rm -rf -- "$fixture" "$account_fixture"' EXIT HUP INT TERM
"$compiler" ${CFLAGS:--O1 -g} -fsanitize=address,undefined -pthread \
 -Wall -Wextra -Werror -Wno-misleading-indentation -DSS_ROOT="\"$account_fixture\"" -Inative \
 native/tests/scraper-account.c native/scraper/account.c native/scraper/store.c \
 -ljson-c -o "$out/account"
ASAN_OPTIONS=detect_leaks=1 "$out/account"
