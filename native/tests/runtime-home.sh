#!/bin/sh
# Execute inside the existing Linux builder. The host source mount is read-only.
set -eu
cd /minpocket
common='native/runtime-home.c native/vendor/lz4/lz4.c native/asset-cache.c native/asset-codec.c native/vendor/near-lossless/near-lossless.c native/vendor/lz4/lz4hc.c native/asset-platform.c native/home-view.c native/home.c native/home-layout-default.c native/game-art.c native/scene.c native/font.c native/ui.c native/style.c native/theme-default.c'
gcc -O1 -g -fsanitize=address,undefined -pthread -Wall -Wextra -Werror -Inative native/tests/runtime-home.c $common -o /out/test-runtime
gcc -O1 -g -fsanitize=address,undefined -pthread -Wall -Wextra -Werror -DMP1_TEST_CATALOG -Inative native/tests/runtime-home.c $common -o /out/test-reference
cp /out/home.startup /minpocket-startup
# Background preparation changes only bounded RGB values; model geometry and
# card/UI content still come from the same original records and source assets.
ASAN_OPTIONS=detect_leaks=0 /out/test-runtime /out/runtime-frame.bin
ASAN_OPTIONS=detect_leaks=0 /out/test-reference /out/reference-frame.bin
python3 native/tests/compare-near-frame.py /out/runtime-frame.bin /out/reference-frame.bin
# Corrupt payloads must not become game data or execute filesystem operations.
cp /out/home.startup /minpocket-startup
printf '\377' | dd of=/minpocket-startup bs=1 seek=520 conv=notrunc status=none
ASAN_OPTIONS=detect_leaks=0 /out/test-runtime invalid
printf 'short' > /minpocket-startup
ASAN_OPTIONS=detect_leaks=0 /out/test-runtime invalid
mkdir -p /out/scan/Games/gba
printf 'isolated scanner test, not a ROM' > /out/scan/Games/gba/Test.gba
/out/library-linux index /out/scan
cp /out/scan/System/Library/catalog.mpl /out/scan-one.mpl
/out/library-linux index /out/scan
cmp /out/scan/System/Library/catalog.mpl /out/scan-one.mpl
rm /out/scan/Games/gba/Test.gba
/out/library-linux index /out/scan
python3 - <<'PY'
import struct
from pathlib import Path
one=Path('/out/scan-one.mpl').read_bytes();empty=Path('/out/scan/System/Library/catalog.mpl').read_bytes()
assert struct.unpack_from('<I',one,12)[0]==1
assert b'Test\0' in one
assert b'Test\0' not in empty
assert b'library-empty\0' in empty
PY
printf 'Runtime frame, malformed cache, dynamic additions/removals: passed\n'
gcc -O1 -g -pthread -Wall -Wextra -Werror -Wno-misleading-indentation -DMP_LIBRARY_TOOL -DMP_LIBRARY_TEST -Inative $common native/library-sd2.c -o /out/test-library-roots
sh native/tests/library-roots.sh /out/test-library-roots

mkdir -p /media/Data/System
cp -r /out/data/Library /media/Data/System/
reload_common=$(printf '%s' "$common" | sed 's@native/asset-platform.c@@')
gcc -O1 -g -fsanitize=address,undefined -pthread -Wall -Wextra -Werror -DMP_RUNTIME_RELOAD_TEST -Inative native/tests/runtime-home.c $reload_common -o /out/test-reload
cp /out/home.startup /minpocket-startup
ASAN_OPTIONS=detect_leaks=0 /out/test-reload /out/reload-frame.bin
printf 'Repeated catalog replacement and worker lifetime: passed\n'

mkdir -p /out/empty/System/Library
python3 - <<'PY_EMPTY'
import struct
from pathlib import Path
Path('/out/empty/System/Library/catalog.mpl').write_bytes(struct.pack('<8s4IQ',b'MPLIB1\0\0',1,0,0,0,1))
PY_EMPTY
/out/library-linux index /out/empty
python3 - <<'PY_EMPTY'
from pathlib import Path
b=Path('/out/empty/System/Library/catalog.mpl').read_bytes()
assert b'library-empty\0' in b
PY_EMPTY
printf 'Empty imported catalog becomes the correct empty Home: passed\n'

# Reject malformed parallel block directories even when their header CRC matches.
python3 - <<'PY_BLOCKS'
import struct,zlib
from pathlib import Path
p=Path('/out');base=(p/'home.startup').read_bytes()
if base[48:56]==b'MPLZ4B1\0':
 for name,offset,value in [('count',56,5),('raw-size',64,0xffffffff),('compressed-size',60,0xffffffff),('empty-block',60,0),('single-block',56,1)]:
  b=bytearray(base);struct.pack_into('<I',b,offset,value)
  struct.pack_into('<I',b,28,0);struct.pack_into('<I',b,28,zlib.crc32(b[:512]))
  (p/('invalid-block-'+name+'.startup')).write_bytes(b)
PY_BLOCKS
for snapshot in /out/invalid-block-*.startup; do
 test -f "$snapshot" || continue
 cp "$snapshot" /minpocket-startup
 ASAN_OPTIONS=detect_leaks=0 /out/test-runtime invalid
 done
# Thread limits must preserve the same result through sequential fallback.
printf '#include <pthread.h>\n#include <errno.h>\nint __wrap_pthread_create(pthread_t *t,const pthread_attr_t *a,void *(*f)(void *),void *c){(void)t;(void)a;(void)f;(void)c;return EAGAIN;}\n' > /out/no-workers.c
gcc -O1 -g -fsanitize=address,undefined -pthread -Wall -Wextra -Werror -Inative native/tests/runtime-home.c /out/no-workers.c $common -Wl,--wrap=pthread_create -o /out/test-no-workers
cp /out/home.startup /minpocket-startup
ASAN_OPTIONS=detect_leaks=0 /out/test-no-workers /out/no-workers-frame.bin
cmp /out/no-workers-frame.bin /out/runtime-frame.bin
printf 'Parallel block bounds and worker failure fallback: passed\n'

# Validate layout dependencies independently of CRC and the compression format.
gcc -O2 -shared -fPIC native/vendor/lz4/lz4.c -o /out/liblz4-test.so
python3 - <<'PY_VISIBLE'
from pathlib import Path
import ctypes as C,struct,zlib
p=Path('/out');b=(p/'home.startup').read_bytes();lib=C.CDLL('/out/liblz4-test.so')
lib.LZ4_decompress_safe.argtypes=[C.c_void_p,C.c_void_p,C.c_int,C.c_int]
lib.LZ4_compress_default.argtypes=[C.c_void_p,C.c_void_p,C.c_int,C.c_int]
rawsize=struct.unpack_from('<I',b,20)[0];raw=bytearray();offset=512
blocks=struct.unpack_from('<I',b,56)[0] if b[48:56]==b'MPLZ4B1\0' else 0
sizes=[struct.unpack_from('<II',b,60+i*8) for i in range(blocks)] if blocks else [(len(b)-512,rawsize)]
for compressed,size in sizes:
 out=C.create_string_buffer(size)
 assert lib.LZ4_decompress_safe(b[offset:offset+compressed],out,compressed,size)==size
 raw.extend(out.raw);offset+=compressed
assert len(raw)==rawsize
if raw[:8] in (b'MPVIEW2\0',b'MPVIEW3\0'):
 for name,at,value in [('height',44,8193),('heading',40,0xffffffff)]:
  bad=bytearray(raw);struct.pack_into('<I',bad,at,value)
  out=C.create_string_buffer(len(bad)+len(bad)//255+32);n=lib.LZ4_compress_default(bytes(bad),out,len(bad),len(out));assert n>0
  header=bytearray(b[:512]);header[48:]=bytes(464);struct.pack_into('<I',header,16,n);struct.pack_into('<I',header,24,zlib.crc32(out.raw[:n]));struct.pack_into('<I',header,28,0);struct.pack_into('<I',header,28,zlib.crc32(header))
  (p/('invalid-visible-'+name+'.startup')).write_bytes(header+out.raw[:n])
PY_VISIBLE
for snapshot in /out/invalid-visible-*.startup; do
 test -f "$snapshot" || continue
 cp "$snapshot" /minpocket-startup
 ASAN_OPTIONS=detect_leaks=0 /out/test-runtime invalid
 done
printf 'Visible-only layout dependency bounds: passed\n'
