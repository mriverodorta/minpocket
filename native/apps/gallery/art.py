#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Screenshots app artwork, drawn from code (no image files): a stack of photos with a pixel landscape in front.

One 48 x 48 source grid in the Storm palette (flat colors, depth from discrete highlight and shadow pixels) renders
the icon at 2x into a transparent 96 x 96 MPART3 (like the other apps since T105) and the Apps banner at 3x on the
dark tile color into a 240 x 144 MPART2.

  art.py preview DIR   writes icon.png and banner.png (8x / 2x enlarged) and converts DIR/*.ppm to PNG
"""
import struct
import sys
import zlib
from pathlib import Path

GRID = 48
OUTLINE = 0x16161E
PALE, PALE_SHADE = 0xC0CAF5, 0x8C96C8
CYAN = 0x7DCFFF
BACK, BACK_LIGHT, BACK_SHADE = 0x9D7CD8, 0xBB9AF7, 0x6A4FA3
MIDDLE, MIDDLE_LIGHT, MIDDLE_SHADE = 0x3D59A1, 0x7AA2F7, 0x2C3F78
SKY = [0x2A3B78, 0x3D59A1, 0x5A7BD0, 0x7AA2F7, 0x9BC3FF]
SUN, SUN_LIGHT = 0xFF9E64, 0xFFC777
PEAK, PEAK_SHADE, SNOW = 0x9D7CD8, 0x6A4FA3, 0xE0E6FF
HILL, HILL_LIGHT, HILL_SHADE = 0x73A942, 0x9ECE6A, 0x4F7A2C
SHADOW = 0x0B0C1C
BANNER = 0x0C0F3B


def card(grid, x, y, w, h, fill, light, shade):
    """A square card with a dark outline, a highlight row/column and a shadow row/column."""
    for row in range(y, y + h):
        for col in range(x, x + w):
            edge = row in (y, y + h - 1) or col in (x, x + w - 1)
            if edge:
                grid[row][col] = OUTLINE
            elif row == y + 1 or col == x + 1:
                grid[row][col] = light
            elif row == y + h - 2 or col == x + w - 2:
                grid[row][col] = shade
            else:
                grid[row][col] = fill


def drop_shadow(grid, x, y, w, h):
    for row in range(y + 2, y + h + 2):
        for col in range(x + 2, x + w + 2):
            if grid[row][col] is None:
                grid[row][col] = SHADOW


def landscape(grid, x, y, w, h):
    """Sky bands, a sun, two mountains with snow and a hill: the photo inside the front frame."""
    for row in range(h):
        band = SKY[min(len(SKY) - 1, row * len(SKY) // max(1, h - 6))]
        for col in range(w):
            grid[y + row][x + col] = band
    sx, sy = x + w - 7, y + 5
    for row in range(-3, 4):
        for col in range(-3, 4):
            if row * row + col * col <= 10:
                grid[sy + row][sx + col] = SUN_LIGHT if row + col < -1 else SUN
    # Mountains: (peak column, peak row, half width)
    for peak, top in ((x + 7, y + 4), (x + 15, y + 8)):
        for row in range(top, y + h):
            spread = row - top
            for col in range(peak - spread, peak + spread + 1):
                if x <= col < x + w:
                    snow = row < top + 3 and abs(col - peak) < 2 + (row - top) // 2
                    grid[row][col] = SNOW if snow else PEAK_SHADE if col > peak else PEAK
    # Hill in front, lit from the left.
    for col in range(w):
        crest = y + h - 6 + ((col - w // 3) ** 2) // 40
        for row in range(max(crest, y), y + h):
            grid[row][x + col] = HILL_LIGHT if row == crest else HILL_SHADE if row >= y + h - 2 else HILL


def source():
    grid = [[None] * GRID for _ in range(GRID)]
    drop_shadow(grid, 4, 5, 28, 24)
    card(grid, 4, 5, 28, 24, BACK, BACK_LIGHT, BACK_SHADE)
    drop_shadow(grid, 9, 10, 29, 25)
    card(grid, 9, 10, 29, 25, MIDDLE, MIDDLE_LIGHT, MIDDLE_SHADE)
    fx, fy, fw, fh = 14, 16, 31, 27
    drop_shadow(grid, fx, fy, fw, fh)
    card(grid, fx, fy, fw, fh, PALE, 0xFFFFFF, PALE_SHADE)
    # Cyan inner frame, then the picture.
    for row in range(fy + 3, fy + fh - 3):
        for col in range(fx + 3, fx + fw - 3):
            grid[row][col] = CYAN
    landscape(grid, fx + 4, fy + 4, fw - 8, fh - 8)
    return grid


def bounds(grid):
    rows = [r for r in range(GRID) if any(v is not None for v in grid[r])]
    cols = [c for c in range(GRID) if any(grid[r][c] is not None for r in range(GRID))]
    return cols[0], rows[0], cols[-1] + 1, rows[-1] + 1


def render(width, height, scale, background):
    """ARGB pixels: the source centered at an integer scale; background None leaves it transparent."""
    grid = source()
    left, top, right, bottom = bounds(grid)
    ox = (width - (right - left) * scale) // 2 - left * scale
    oy = (height - (bottom - top) * scale) // 2 - top * scale
    out = []
    for y in range(height):
        for x in range(width):
            gx, gy = (x - ox) // scale, (y - oy) // scale
            value = grid[gy][gx] if 0 <= gx < GRID and 0 <= gy < GRID and x >= ox and y >= oy else None
            if value is None:
                out.append(0 if background is None else 0xFF000000 | background)
            else:
                out.append(0xFF000000 | value)
    return out


def mpart(magic, width, height, argb):
    body = struct.pack("<%dI" % len(argb), *argb)
    return struct.pack("<8sIIII", magic, width, height, len(body), zlib.crc32(body)) + body


def icon():
    # MPART3: transparent outside the artwork; the RGB of transparent pixels is 0.
    return mpart(b"MPART3\0\0", 96, 96, render(96, 96, 2, None))


def banner():
    # MPART2: opaque XRGB on the dark tile color, like the File Manager and Input+ banners.
    return mpart(b"MPART2\0\0", 240, 144, [p & 0xFFFFFF for p in render(240, 144, 3, BANNER)])


def png(path, width, height, rgba, scale=1):
    rows = []
    for y in range(height * scale):
        line = bytearray(b"\0")
        for x in range(width * scale):
            v = rgba[(y // scale) * width + x // scale]
            line += bytes(((v >> 16) & 255, (v >> 8) & 255, v & 255, v >> 24))
        rows.append(bytes(line))

    def chunk(name, data):
        return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))

    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">2I5B", width * scale,
                           height * scale, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(b"".join(rows))) +
                           chunk(b"IEND", b""))


def preview(directory):
    out = Path(directory)
    out.mkdir(parents=True, exist_ok=True)
    png(out / "icon.png", 96, 96, render(96, 96, 2, None), 4)
    png(out / "banner.png", 240, 144, render(240, 144, 3, BANNER), 2)
    for ppm in out.glob("*.ppm"):
        magic, dimensions, depth, pixels = ppm.read_bytes().split(b"\n", 3)
        width, height = map(int, dimensions.split())
        assert magic == b"P6" and depth == b"255" and len(pixels) == width * height * 3
        rgba = [0xFF000000 | pixels[i] << 16 | pixels[i + 1] << 8 | pixels[i + 2] for i in range(0, len(pixels), 3)]
        png(ppm.with_suffix(".png"), width, height, rgba)
        ppm.unlink()


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "preview":
        preview(sys.argv[2])
    else:
        sys.exit(__doc__)
