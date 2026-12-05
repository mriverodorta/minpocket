#!/bin/sh
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
cd "$root"
case $(uname -s) in Linux) ;; *) echo 'Startup checks require Linux.' >&2; exit 2;; esac
out=${1:-build/tests/startup}
mkdir -p "$out"
out=$(cd "$out" && pwd)
compiler=${CC:-cc}
flags='-Wall -Wextra -Werror -Wno-misleading-indentation'
"$compiler" -O2 $flags scripts/pack-startup-cache.c native/vendor/lz4/lz4.c native/vendor/lz4/lz4hc.c -o "$out/pack"
"$compiler" -O1 -g -fsanitize=address,undefined $flags native/tests/crc32-combine.c -lz -o "$out/crc-combine"
"$out/crc-combine"
python3 - "$out" <<'PYFIX'
from pathlib import Path
import random,sys
p=Path(sys.argv[1]);(p/'first').write_bytes(bytes(range(256))*13000);(p/'second').write_bytes(random.Random(7).randbytes(1500000))
PYFIX
rm -f "$out/fixture.mpsc"
"$out/pack" org.minpocket.fixture 1.0.0 "$out/fixture.mpsc" "frontend=$out/first" "library=$out/second"
for crc_mode in 0 1; do
 "$compiler" -O1 -g -pthread -fsanitize=address,undefined -DMP_STARTUP_CRC_COMBINE="$crc_mode" $flags native/tests/startup-cache.c native/session/startup-cache.c native/sdk/startup-cache.c native/vendor/lz4/lz4.c -o "$out/codec-$crc_mode"
 cp "$out/fixture.mpsc" "$out/damaged-$crc_mode.mpsc"
 "$out/codec-$crc_mode" "$out/damaged-$crc_mode.mpsc" "$out/first" "$out/second"
done
"$compiler" -O2 -pthread $flags -DMP_STARTUP_FALLBACK_TIMEOUT_MS=250 \
 "-DMP_STARTUP_CACHE_ROOT=\"$out/worker-data\"" native/tests/startup-boot.c native/session/startup-boot.c \
 native/session/startup-cache.c native/sdk/startup-cache.c native/vendor/lz4/lz4.c -Wl,--wrap=pread -o "$out/on-demand-worker"
"$out/on-demand-worker" "$out/fixture.mpsc"
"$compiler" -O2 $flags "-DMP_UI_CPU_POLICY=\"$out/cpu-min\"" "-DMP_UI_CPU_MAX_POLICY=\"$out/cpu-max\"" "-DMP_UI_GPU_POLICY=\"$out/gpu-min\"" "-DMP_UI_CPU_LOCK=\"$out/cpu-lock\"" native/tests/ui-performance.c native/ui-performance.c -o "$out/cpu"
"$out/cpu"
"$compiler" -O1 -g -fsanitize=address,undefined $flags native/tests/ui-cpu-lease.c -o "$out/cpu-owned"
"$out/cpu-owned"
"$compiler" -O1 -g -fsanitize=address,undefined $flags native/tests/ui-gpu-lease.c -o "$out/cpu-gpu-owned"
"$out/cpu-gpu-owned"
"$compiler" -O2 $flags native/tests/shutdown-storage.c -o "$out/shutdown"
"$out/shutdown"
