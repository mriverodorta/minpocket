"""Reuse the stable linear vmemmap base within each RAM initialization range."""
from pathlib import Path
import sys

path = Path(sys.argv[1]) / "mm/mm_init.c"
source = path.read_text()
start = source.index("void __meminit memmap_init_range(")
end = source.index("\nstatic void __init memmap_init_zone_range(", start)
original = source[start:end]
updated = original
changes = (
    ("\tstruct page *page;", "\tstruct page *page, *first_page;"),
    ("\tfor (pfn = start_pfn; pfn < end_pfn; ) {", """\t/* memstart_addr is fixed before page initialization and read-only later.
\t * Compute this after any ZONE_DEVICE adjustment to start_pfn. */
\tfirst_page = pfn_to_page(start_pfn);
\tfor (pfn = start_pfn; pfn < end_pfn; ) {"""),
    ("\t\tpage = pfn_to_page(pfn);",
     "\t\tpage = first_page + (pfn - start_pfn);"),
)
for old, new in changes:
    if updated.count(old) != 1:
        raise SystemExit(f"Expected one MP1 memory-init anchor: {old}")
    updated = updated.replace(old, new, 1)
path.write_text(source[:start] + updated + source[end:])
