#!/usr/bin/env python3
"""SDK ABI policy check (owner decision 2026-12-01: soname majors; every SDK/UI change is compatible or breaking).

  abi.py dump LIB            print "soname", then one "NODE SYMBOL" line per exported symbol (sorted)
  abi.py check LIB BASELINE  compare a built library with its recorded baseline
  abi.py map BASELINE        print a version script with explicit symbols, one node per version

Compatible: every baseline symbol is still exported in the same version node, and new symbols are only in version
nodes the baseline does not have. Anything else is breaking and requires a new soname major (libminpocket.so.2 ...),
which starts a new baseline. Uses binutils `objdump` (Linux build environment).
"""
import re
import subprocess
import sys
from pathlib import Path


def dump(lib):
    text = subprocess.run(["objdump", "-T", "-p", lib], check=True, capture_output=True, text=True).stdout
    soname = re.search(r"^\s*SONAME\s+(\S+)", text, re.M)
    if not soname:
        raise SystemExit(f"{lib}: no SONAME")
    symbols = set()
    for line in text.splitlines():
        # objdump -T: ADDRESS FLAGS SECTION SIZE VERSION NAME ; exported = defined (section is not *UND*)
        fields = line.split()
        if len(fields) < 6 or "*UND*" in line or not re.fullmatch(r"[0-9a-f]{8,16}", fields[0]) or \
                fields[1] not in ("g", "w", "u"):
            continue
        version, name = fields[-2], fields[-1]
        if version in (".protected", ".hidden", ".internal"):
            version = fields[-3]
        if version.startswith("(") or version in ("Base",) or version.startswith("GLIBC"):
            continue
        if name != version:  # skip the version-definition symbols themselves
            symbols.add((version, name))
    return soname.group(1), sorted(symbols)


def read_baseline(path):
    lines = [l for l in Path(path).read_text().splitlines() if l and not l.startswith("#")]
    soname, rest = lines[0], [tuple(l.split()) for l in lines[1:]]
    return soname, sorted(rest)


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "dump":
        soname, symbols = dump(sys.argv[2])
        print(soname)
        for node, name in symbols:
            print(node, name)
        return 0
    if len(sys.argv) == 4 and sys.argv[1] == "check":
        soname, built = dump(sys.argv[2])
        base_soname, base = read_baseline(sys.argv[3])
        if soname != base_soname:
            print(f"{soname}: new soname major (baseline {base_soname}); record a new baseline for it.")
            return 0
        built_map, base_nodes = dict((n, v) for v, n in built), {v for v, _ in base}
        problems = []
        for node, name in base:
            if name not in built_map:
                problems.append(f"removed {name} ({node})")
            elif built_map[name] != node:
                problems.append(f"moved {name}: {node} -> {built_map[name]}")
        added = [(v, n) for v, n in built if (v, n) not in set(base)]
        for node, name in added:
            if node in base_nodes:
                problems.append(f"added {name} to existing version {node}; use a new version node")
        if problems:
            print(f"{soname}: breaking ABI change without a new soname major:")
            print("\n".join("  " + p for p in problems))
            return 1
        if added:
            print(f"{soname}: compatible; {len(added)} new symbol(s) in new version node(s). Update the baseline.")
        else:
            print(f"{soname}: ABI matches the baseline ({len(base)} symbols).")
        return 0
    if len(sys.argv) == 3 and sys.argv[1] == "map":
        _, base = read_baseline(sys.argv[2])
        nodes = []
        for node, _ in base:
            if node not in nodes:
                nodes.append(node)
        nodes.sort(key=lambda v: [int(x) for x in re.findall(r"\d+", v)])
        out, previous = [], None
        for index, node in enumerate(nodes):
            names = [n for v, n in base if v == node]
            out.append(f"{node} {{")
            out.append(" global:")
            out.extend(f"  {n};" for n in names)
            if index == 0:
                out.append(" local: *;")
            out.append(f"}}{(' ' + previous) if previous else ''};")
            out.append("")
            previous = node
        print("\n".join(out).rstrip())
        return 0
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main())
