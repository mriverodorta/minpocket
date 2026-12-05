"""Normalize protected boot-root metadata without rewriting retained payloads."""
import stat

LIMIT = 128 * 1024 * 1024


def normalize_runtime_ancestors(raw):
    """Protect /var before applications start; preserve /tmp and all other bytes.

    The input and output use the existing newc format. Only /var's eight-byte
    mode field can change. Reject unexpected owners, types or malformed input
    instead of following a writable alias or silently creating another layout.
    """
    if type(raw) is not bytes or not 110 <= len(raw) <= LIMIT:
        raise ValueError("Invalid bounded boot archive")
    position, found, names, entries = 0, None, set(), 0
    while True:
        start = position
        if position + 110 > len(raw) or raw[position:position + 6] != b"070701":
            raise ValueError("Invalid newc header")
        fields = raw[position + 6:position + 110]
        if any(c not in b"0123456789abcdefABCDEF" for c in fields):
            raise ValueError("Invalid newc numeric field")
        values = [int(fields[i:i + 8], 16) for i in range(0, 104, 8)]
        size, length = values[6], values[11]
        if not 1 <= length <= 4096 or position + 110 + length > len(raw):
            raise ValueError("Invalid newc name length")
        name = raw[position + 110:position + 110 + length]
        if name[-1:] != b"\0" or b"\0" in name[:-1]:
            raise ValueError("Invalid newc name")
        name = name[:-1]
        canonical = name[2:] if name.startswith(b"./") else name
        if (not canonical or canonical.startswith(b"/") or canonical in names
                or (canonical != b"." and any(x in (b"", b".", b"..") for x in canonical.split(b"/")))):
            raise ValueError("Invalid or duplicate boot path")
        names.add(canonical)
        data = (position + 110 + length + 3) & ~3
        position = (data + size + 3) & ~3
        if position > len(raw):
            raise ValueError("Truncated newc payload")
        entries += 1
        if canonical == b"var":
            if (stat.S_IFMT(values[1]) != stat.S_IFDIR or values[1] & 0o7000
                    or values[2] or values[3] or size):
                raise ValueError("Expected a root-owned ordinary /var directory")
            found = (start + 14, values[1])
        if canonical == b"TRAILER!!!":
            if size or any(raw[position:]):
                raise ValueError("Invalid newc trailer or trailing data")
            break
    if found is None:
        raise ValueError("Missing protected /var directory")
    offset, old = found
    mode = stat.S_IFDIR | 0o755
    replacement = f"{mode:08x}".encode()
    result = raw[:offset] + replacement + raw[offset + 8:]
    assert len(result) == len(raw)
    return result, {"path": "var", "old_mode": oct(old), "new_mode": oct(mode),
                    "changed": old != mode, "mode_field_offset": offset,
                    "entries_including_trailer": entries,
                    "only_var_mode_field_can_change": True}
