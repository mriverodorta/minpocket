#!/bin/sh
# Component checks. Synthetic fixtures only: no device, game library, network
# access, downloaded artwork or credentials. Output: build/tests/ (ignored).
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root"
case $(uname -s) in Linux) ;; *) echo 'Component checks require Linux.' >&2; exit 2;; esac
out=$(mkdir -p "${1:-build/tests}" && cd "${1:-build/tests}" && pwd)
compiler=${CC:-cc}
step() { printf '\n== %s\n' "$*"; }

step 'Generated sources match their inputs'
python3 design/compile-home.py --check
python3 design/compile-theme.py --check
python3 design/compile-navigation.py --check
python3 native/fonts/monogram/generate.py --check

step 'Boot: startup-cache handoff and boot file permissions'
python3 boot/test-startup-cache.py "$out/boot"
python3 production/test-boot-permissions.py

step 'ScreenScraper application authentication (synthetic values)'
python3 scripts/test-screenscraper-auth.py

step 'SDK: components, Clay layout, scenes, keyboard, themes, runtime images, ABI baselines'
# GCC (unlike Clang) warns on one-line Clay statements; the device recipes disable that warning too.
# Test RUNPATHs cover direct dependencies only; libminpocket-ui.so.1 finds libminpocket.so.1 here.
LD_LIBRARY_PATH="$out/sdk${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" make -s -C native/sdk CC="$compiler" OUT="$out/sdk" \
 CFLAGS="${CFLAGS:--O2} -Wno-misleading-indentation" \
 check-ui check-keyboard check-keyboard-shared check-keyboard-session check-components \
 check-document check-scene-assets check-carousel check-scene-return check-scene-raster \
 check-shelf check-scene-gpu-assets check-runtime-image check-abi
# These run as root against an installed system: compiled themes in
# /usr/share/minpocket-themes and the UI fonts in /usr/share/minpocket/fonts.
# scripts/install-test-assets.sh installs them on a disposable root test host.
system_checks='check-style check-theme check-scene check-scene-workspace check-scene-system check-scene-themes check-resources check-scene-preload'
if [ "${MP_CHECK_SYSTEM_ASSETS:-0}" = 1 ]; then
 # Scene checks read compiled themes next to their JSON sources (ignored build output).
 for theme in native/themes/*.json; do
  python3 production/compile-theme-package.py "$theme" "${theme%.json}.mpt"
  python3 production/compile-theme-layout.py "$theme" "${theme%.json}.mpl"
 done
 # check-resources rasterizes SVG theme icons through Node and @resvg/resvg-js.
 if ! node -e "require('@resvg/resvg-js')" >/dev/null 2>&1; then
  system_checks=$(printf '%s' "$system_checks" | sed 's/ check-resources//')
  echo 'Skipped check-resources: needs node with @resvg/resvg-js in its module path.'
 fi
 LD_LIBRARY_PATH="$out/sdk${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" make -s -C native/sdk CC="$compiler" OUT="$out/sdk" \
  CFLAGS="${CFLAGS:--O2} -Wno-misleading-indentation" $system_checks
else
 echo "Skipped (run scripts/install-test-assets.sh on a disposable root test host, then MP_CHECK_SYSTEM_ASSETS=1): $system_checks"
fi

step 'Session services, app platform, notifications and audio'
native/session/check.sh "$out/session"
native/session/check-startup.sh "$out/startup"
native/apps/platform/check-temporary-source.sh "$out/temporary-source"

step 'Screen documents'
# musl and macOS keep libm inside libc; glibc needs it on the link line.
CC="$compiler -Wl,--no-as-needed -lm" native/screen/check.sh "$out/screen"

step 'Scraper (network mocked)'
native/scraper/check.sh "$out/scraper"

step 'File Manager core'
make -s -C native/apps/file-manager OUT="$out/file-manager" CC="$compiler" "$out/file-manager/check"
rm -rf "$out/file-manager/primary" "$out/file-manager/secondary"
mkdir -p "$out/file-manager/primary/Roms/gba" "$out/file-manager/secondary/Music"
printf 'synthetic file, not a ROM\n' > "$out/file-manager/primary/Roms/gba/Example.gba"
printf 'synthetic\n' > "$out/file-manager/secondary/Music/example.txt"
"$out/file-manager/check" "$out/file-manager/primary" "$out/file-manager/secondary"

step 'Renderer, indicators and asset cache'
sdk="$out/sdk"
common='native/asset-cache.c native/asset-codec.c native/vendor/lz4/lz4.c native/vendor/lz4/lz4hc.c native/vendor/near-lossless/near-lossless.c native/home.c native/home-view.c native/home-layout-default.c native/game-art.c native/scene.c native/scene-runtime.c native/font.c native/ui.c native/style.c native/theme-default.c native/status-bar.c native/battery.c native/wifi.c native/indicators/battery.c native/indicators/wifi.c native/indicators/clock.c native/indicators/activity.c'
for name in scene style font battery clock status-registry home-flex home-captions asset-cache; do
 "$compiler" ${CFLAGS:--O1 -g} -pthread -Wall -Wextra -Werror -Wno-misleading-indentation -DMP1_TEST_CATALOG -Inative \
  "native/tests/$name.c" $common -L"$sdk" -Wl,-rpath,"$sdk" -lminpocket-ui -lminpocket -lm ${LDFLAGS:-} -o "$out/$name"
 "$out/$name"
done
printf '\nAll component checks passed.\n'
