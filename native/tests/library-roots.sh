#!/bin/sh
# Supply a minpocket-library built with MP_LIBRARY_TEST.
set -eu
library=$1
fixture=$(mktemp -d)
trap 'rm -rf "$fixture"' EXIT
primary=$fixture/Data
secondary=$fixture/SD2
cid=0123456789abcdef0123456789abcdef
volume=$secondary/$cid-p1
mkdir -p "$primary/Games/gba" "$volume/ROMS/Sony PlayStation (PS)" \
    "$volume/Games/gba" "$secondary/$cid-p2/Roms/snes"
touch "$primary/Games/gba/Same.gba" "$volume/Games/gba/Same.gba" \
    "$volume/ROMS/Sony PlayStation (PS)/CD.m3u" "$secondary/$cid-p2/Roms/snes/Cart.sfc"
ln -s "$primary/Games/gba/Same.gba" "$volume/Games/gba/Link.gba"
"$library" index "$primary" "$secondary"
test -d "$primary/Bios" && test -d "$primary/Saves" && test -d "$primary/States"
test -d "$primary/Palettes/gb" && test -d "$primary/Palettes/nes"
for system in gb gbc gba nes snes psx; do test -d "$primary/Roms/$system"; done
cp "$primary/System/Library/catalog.mpl" "$fixture/first"
"$library" index "$primary" "$secondary"
cmp "$fixture/first" "$primary/System/Library/catalog.mpl"
mkdir -p "$primary/Roms/gb"
touch "$primary/Roms/gb/Cart.gb"
mv "$secondary" "$fixture/ejected"
"$library" index "$primary" "$secondary"
cp "$primary/System/Library/catalog.mpl" "$fixture/removed"
mv "$fixture/ejected" "$secondary"
"$library" index "$primary" "$secondary"
python3 - "$fixture" "$cid" <<'PY'
from pathlib import Path
import struct
import sys

root = Path(sys.argv[1])
cid = sys.argv[2]

def entries(path):
    data = path.read_bytes()
    count = struct.unpack_from("<I", data, 12)[0]
    strings = lambda record, offset: record[offset:].split(b"\0", 1)[0].decode()
    records = {}
    for i in range(count):
        record = data[32 + i * 2628:32 + (i + 1) * 2628]
        records[strings(record, 2032)] = strings(record, 0), strings(record, 336)
    assert len(records) == count
    return records

base = "Games/gba/Same.gba"
card = f"SD2/{cid}-p1/{base}"
disc = f"SD2/{cid}-p1/ROMS/Sony PlayStation (PS)/CD.m3u"
snes = f"SD2/{cid}-p2/Roms/snes/Cart.sfc"
first = entries(root / "first")
assert set(first) == {base, card, disc, snes}, first
assert first[base][0] != first[card][0]
assert first[disc][1] == "PS1"
assert set(entries(root / "removed")) == {base, "Roms/gb/Cart.gb"}
assert entries(root / "Data/System/Library/catalog.mpl") == first | {
    "Roms/gb/Cart.gb": entries(root / "removed")["Roms/gb/Cart.gb"],
}
PY
printf 'Primary and secondary libraries, removal, and stable IDs passed\n'
