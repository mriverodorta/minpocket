#!/bin/sh
# eMMC todo 7.2/7.3: persistent library index on `data` with a removable games card.
# Supply a minpocket-library built with MP_LIBRARY_TEST and these fixture paths (Linux):
#   -DMP_LIBRARY_V3_MARKER='"/tmp/mp-library-emmc/v2"' -DMP_PROC_MOUNTS='"/tmp/mp-library-emmc/mounts"'
#   -DMP_GAMES_ROOT='"/tmp/mp-library-emmc/Games"'
set -eu
library=$1
fixture=/tmp/mp-library-emmc
rm -rf "$fixture"
trap 'rm -rf "$fixture"' EXIT
data=$fixture/Data
catalog=$data/System/Library/catalog.mpl
mkdir -p "$fixture/Games" "$data/Roms/gb"
: > "$fixture/v2"
card_in() { printf '/dev/mmcblk1p3 %s exfat ro,nosuid,nodev,noexec 0 0\n' "$fixture/Games" > "$fixture/mounts"; }
card_out() { : > "$fixture/mounts"; }
flags() {
    python3 - "$catalog" <<'PY'
import struct, sys
data = open(sys.argv[1], "rb").read()
count = struct.unpack_from("<I", data, 12)[0]
out = []
for i in range(count):
    record = data[32 + i * 2628:32 + (i + 1) * 2628]
    rom = record[2032:].split(b"\0", 1)[0].decode()
    text = record[336 + 160:].split(b"\0", 1)[0].decode()
    flags = struct.unpack_from("<I", record, 2624)[0]
    out.append(f"{rom or '-'}:{flags}" + (f":{text}" if flags & 2 else ""))
print(" ".join(sorted(out)))
PY
}
expect() { got=$(flags); [ "$got" = "$1" ] || { printf 'expected: %s\n     got: %s\n' "$1" "$got" >&2; exit 1; }; }

# 1. Empty card missing on first boot: the placeholder asks for the games card, not for files.
card_out
mv "$data/Roms" "$fixture/Roms.out"
"$library" index "$data"
expect "-:2:Insert the games card to see your games."
mv "$fixture/Roms.out" "$data/Roms"

# 2. Card in: scan, signature recorded; a second pass with nothing changed writes nothing.
card_in
printf 'a' > "$data/Roms/gb/A.gb"; printf 'bb' > "$data/Roms/gb/B.gb"
"$library" index "$data"
expect "Roms/gb/A.gb:1 Roms/gb/B.gb:1"
grep -q '^MPSRC1 v2=1 present=1 ' "$data/System/Library/catalog.source"
cp "$catalog" "$fixture/first"
"$library" index "$data"
cmp "$catalog" "$fixture/first"

# 3. Card out: games stay in the library (no prune); A has a valid cached copy, B is marked missing.
dir=g-test
mkdir -p "$data/System/RomCache/$dir"
printf 'a' > "$data/System/RomCache/$dir/0"
printf 'MPRC1\nG\tRoms/gb/A.gb\t%s\t1\t00000000\t1\nF\tRoms/gb/A.gb\t1\t0\t0\t00000000\n' "$dir" > "$data/System/RomCache/index"
card_out
mv "$data/Roms" "$fixture/Roms.out"; mkdir -p "$data/Roms"
"$library" index "$data"
expect "Roms/gb/A.gb:5 Roms/gb/B.gb:9"

# 4. Card back with the same contents: no rescan, flags only. A's cached copy no longer matches the card
#    file's mtime (recorded 0), so it is no longer "on device"; B is playable again.
rm -rf "$data/Roms"; mv "$fixture/Roms.out" "$data/Roms"
card_in
"$library" index "$data"
expect "Roms/gb/A.gb:1 Roms/gb/B.gb:1"

# 5. A game added on a PC changes the folder time: one rescan picks it up; removal is pruned.
printf 'c' > "$data/Roms/gb/C.gb"; rm "$data/Roms/gb/B.gb"
"$library" index "$data"
expect "Roms/gb/A.gb:1 Roms/gb/C.gb:1"

# 6. A File Manager write window bumps the generation: the next pass rescans even with the same folder times.
gen=$data/System/Library/games.generation
before=$(sed -n 's/.*generation=\([0-9]*\).*/\1/p' "$data/System/Library/catalog.source")
printf '%s\n' $((before + 1)) > "$gen"
"$library" index "$data"
grep -q "generation=$((before + 1))" "$data/System/Library/catalog.source"
printf 'Library index: card missing, cached flags, unchanged-signature skip and rescans passed\n'
