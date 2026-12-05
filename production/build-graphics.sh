#!/bin/sh
# Run in a Linux build environment with the board-qualified Mali/glibc closure.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
test "$#" = 3 || { echo 'Usage: production/build-graphics.sh QUALIFIED_LIB_DIR LICENSE_DIR NEW_OUTPUT_DIR' >&2; exit 2; }
libs=$(cd "$1" && pwd)
licenses=$(cd "$2" && pwd)
out=$3
test ! -e "$out"
mkdir -p "$out"
out=$(cd "$out" && pwd)
compiler=${MP_GRAPHICS_CC:-aarch64-linux-gnu-gcc}
"$compiler" -O2 -Wall -Wextra -Werror -Wno-misleading-indentation -DEGL_NO_X11 -DEGL_NO_PLATFORM_SPECIFIC_TYPES -I/usr/include/libdrm \
 "$root/native/graphics/worker.c" -L"$libs" -Wl,-rpath-link,"$libs" -l:libmali.so.1 -o "$out/minpocket-gpu-compositor"
python3 "$root/production/package-graphics.py" "$libs" "$out/minpocket-gpu-compositor" "$licenses" "$out/minpocket-graphics.runtime"
