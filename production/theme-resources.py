#!/usr/bin/env python3
"""Compile theme-owned fonts and icons into bounded, non-executable resources."""
import io
import hashlib
import json
import re
import struct
import subprocess
import zlib
from pathlib import Path

SEMANTICS = json.loads((Path(__file__).parents[1] / 'native/icons/semantics.json').read_text())
FALLBACKS = {'lucide', 'material', 'phosphor', 'tabler'}
LIMIT = 4 * 1024 * 1024


def relative_file(root, value):
    if not isinstance(value, str):
        raise ValueError('Resource paths must be strings')
    path = Path(value)
    if path.is_absolute() or '..' in path.parts or not path.parts:
        raise ValueError('Resources must use relative theme paths')
    current = root
    for part in path.parts:
        current /= part
        if current.is_symlink():
            raise ValueError('Resource paths cannot contain symlinks')
    if not current.is_file() or current.stat().st_size > LIMIT:
        raise ValueError('Missing resource or resource exceeds 4 MiB')
    return current


def fields(value, required, optional=()):
    if not isinstance(value, dict) or set(value) - set(required) - set(optional) or set(required) - set(value):
        raise ValueError('Invalid resource fields')


def label(value):
    if not isinstance(value, str) or not re.fullmatch(r'[ -~]{1,63}', value):
        raise ValueError('Resource names require 1..63 ASCII characters')
    return value.encode().ljust(64, b'\0')


def normalized_font(path, axes=None):
    from fontTools.ttLib import TTFont
    from fontTools.varLib.instancer import instantiateVariableFont
    from fontTools.pens.recordingPen import DecomposingRecordingPen
    from fontTools.pens.ttGlyphPen import TTGlyphPen
    from fontTools.pens.cu2quPen import Cu2QuPen
    from fontTools.fontBuilder import FontBuilder
    font = TTFont(path, lazy=False, checkChecksums=2, recalcTimestamp=False)
    if axes is not None and (not isinstance(axes, dict) or any(type(v) not in (float, int) for v in axes.values())):
        raise ValueError('Invalid font axes')
    if 'fvar' in font:
        values = {a.axisTag: a.defaultValue for a in font['fvar'].axes}
        if axes:
            if set(axes) - set(values):
                raise ValueError('Unknown font axis')
            values.update(axes)
        font = instantiateVariableFont(font, values, inplace=True)
    elif axes:
        raise ValueError('Static font has no axes')
    if not {'head', 'hhea', 'hmtx', 'maxp', 'cmap'} <= set(font.keys()) or not ('glyf' in font or 'CFF ' in font):
        raise ValueError('Expected a TrueType or OpenType outline font')
    cmap = font.getBestCmap() or {}
    if not all(c in cmap for c in range(32, 127)):
        raise ValueError('Text fonts must contain printable ASCII')
    # Produce one restricted TrueType representation. Flatten components and
    # convert CFF cubic outlines on the host. The runtime accepts neither CFF
    # bytecode nor recursive composite glyphs nor OpenType layout tables.
    glyphs = font.getGlyphSet()
    order = font.getGlyphOrder()
    if len(order) > 16384:
        raise ValueError('Text fonts support at most 16384 glyphs')
    outlines = {}
    for name in order:
        recording = DecomposingRecordingPen(glyphs)
        glyphs[name].draw(recording)
        pen = TTGlyphPen(None)
        recording.replay(Cu2QuPen(pen, max_err=1.0, reverse_direction=False))
        outlines[name] = pen.glyph()
    builder = FontBuilder(font['head'].unitsPerEm, isTTF=True)
    builder.setupGlyphOrder(order)
    builder.setupCharacterMap(cmap)
    builder.setupGlyf(outlines)
    builder.setupHorizontalMetrics(font['hmtx'].metrics)
    builder.setupHorizontalHeader(ascent=font['hhea'].ascent, descent=font['hhea'].descent, lineGap=font['hhea'].lineGap)
    family = 'MP Theme ' + hashlib.sha256(path.read_bytes()).hexdigest()[:12]
    builder.setupNameTable({'familyName':family,'styleName':'Regular','uniqueFontIdentifier':family+'-Compiled','fullName':family,'psName':family.replace(' ','-'),'version':'Version 1.0'})
    builder.setupOS2(sTypoAscender=font['hhea'].ascent,sTypoDescender=font['hhea'].descent,usWinAscent=max(0,font['hhea'].ascent),usWinDescent=max(0,-font['hhea'].descent))
    builder.setupPost()
    builder.setupMaxp()
    for record in font['name'].names:
        if record.nameID in (0,13,14):
            builder.font['name'].setName(record.toUnicode(),record.nameID,record.platformID,record.platEncID,record.langID)
    font = builder.font
    font.recalcTimestamp = False
    font['head'].created = font['head'].modified = 2082844800
    out = io.BytesIO()
    font.save(out)
    data = out.getvalue()
    if not 16 <= len(data) <= LIMIT:
        raise ValueError('Compiled font exceeds 4 MiB')
    return data


def image(root, item, edge=None):
    from PIL import Image, ImageFont, ImageDraw
    fields(item, ['file'], ['glyph', 'width', 'height', 'mask'])
    path = relative_file(root, item['file'])
    w = edge if edge else item.get('width', 48)
    h = edge if edge else item.get('height', w)
    if type(w) is not int or type(h) is not int or not 1 <= w <= 512 or not 1 <= h <= 512:
        raise ValueError('Icon dimensions require 1..512 pixels')
    if 'mask' in item and type(item['mask']) is not bool:
        raise ValueError('Icon mask requires a boolean')
    if 'glyph' in item:
        from fontTools.ttLib import TTFont
        glyph = item['glyph']
        if not isinstance(glyph, str) or not re.fullmatch(r'[0-9a-fA-F]{1,6}', glyph):
            raise ValueError('Icon-font glyph requires a hexadecimal codepoint')
        cp = int(glyph, 16)
        font = TTFont(path, lazy=False)
        if cp > 0x10ffff or cp not in (font.getBestCmap() or {}):
            raise ValueError('Icon font does not contain the mapped glyph')
        face = ImageFont.truetype(str(path), 256)
        box = face.getbbox(chr(cp))
        if box[2] <= box[0] or box[3] <= box[1]:
            raise ValueError('Icon-font glyph has no outline')
        canvas = Image.new('RGBA', (box[2] - box[0], box[3] - box[1]))
        ImageDraw.Draw(canvas).text((-box[0], -box[1]), chr(cp), font=face, fill='white')
    elif path.suffix.lower() == '.svg':
        # resvg does not execute SVG scripts. Reject linked resources and text
        # fonts so compilation cannot import files or machine-specific fonts.
        text = path.read_text()
        if re.search(r'<!DOCTYPE|<!ENTITY|<\s*(?:script|image|foreignObject|text)\b|(?:href|url)\s*[=(]', text, re.I):
            raise ValueError('SVG icons must contain self-contained vector paths')
        p = subprocess.run(['node', str(Path(__file__).with_name('theme-svg.cjs')), str(path), str(w), str(h)], capture_output=True, check=True)
        canvas = Image.open(io.BytesIO(p.stdout)).convert('RGBA')
    else:
        with Image.open(path) as source:
            if source.width > 1920 or source.height > 1440:
                raise ValueError('Icon source exceeds 1920x1440')
            canvas = source.convert('RGBA')
    canvas.thumbnail((w, h), Image.Resampling.LANCZOS)
    result = Image.new('RGBA', (w, h))
    result.paste(canvas, ((w - canvas.width) // 2, (h - canvas.height) // 2))
    if not result.getchannel('A').getbbox():
        raise ValueError('Icon has no visible pixels')
    return result


def compile_resources(model, root):
    resources = model.get('resources', {})
    fields(resources, [], ['fonts', 'icon_sets', 'icons'])
    identity = model['id']
    if resources and not identity:
        raise ValueError('MinPocket Default does not accept pack resources')
    payloads, records, assets = {}, [], {}
    for kind, key in [(1, 'fonts'), (2, 'icon_sets')]:
        entries = resources.get(key, [])
        if not isinstance(entries, list) or len(entries) > 2:
            raise ValueError('A theme supports two text faces and two icon sets')
        for slot, item in enumerate(entries):
            fields(item, ['name', 'file', 'license'] if kind == 1 else ['name', 'fallback', 'mapping', 'license'], ['axes'] if kind == 1 else [])
            name = label(item['name'])
            license_path = relative_file(root, item['license'])
            license_data = license_path.read_bytes()
            if not license_data or len(license_data) > 65536:
                raise ValueError('Resource license requires 1..65536 bytes')
            payloads[f'resources/licenses/{kind}-{slot}.txt'] = license_data
            if kind == 1:
                data = normalized_font(relative_file(root, item['file']), item.get('axes'))
                filename = f'resources/font-{slot}.ttf'
            else:
                fallback = item['fallback']
                mapping = item['mapping']
                if fallback not in FALLBACKS or not isinstance(mapping, dict) or set(mapping) - set(SEMANTICS) or not mapping:
                    raise ValueError('Invalid semantic mapping or fallback icon set')
                payloads[f'resources/licenses/fallback-{fallback}.txt'] = (Path(__file__).parents[1] / f'native/icons/smooth/{fallback}-LICENSE').read_bytes()
                base = bytearray((Path(__file__).parents[1] / f'native/icons/smooth/{fallback}.mpi').read_bytes())
                for edge in (32, 48):
                    for semantic, source in mapping.items():
                        mask = image(root, source, edge).getchannel('A').tobytes()
                        offset = 16 + (len(SEMANTICS) * 32 * 32 if edge == 48 else 0) + SEMANTICS.index(semantic) * edge * edge
                        base[offset:offset + len(mask)] = mask
                data = bytes(base)
                filename = f'resources/icons-{slot}.mpi'
            payloads[filename] = data
            records.append(struct.pack('<4I64s', kind, slot, len(data), zlib.crc32(data), name))
    icons = resources.get('icons', {})
    if not isinstance(icons, dict) or len(icons) > 24:
        raise ValueError('A theme supports 24 named resource icons')
    for name, item in icons.items():
        if not re.fullmatch(r'[A-Za-z][A-Za-z0-9_-]{0,62}', name) or name in model.get('assets', {}):
            raise ValueError('Invalid or duplicate named icon')
        im = image(root, item)
        mask = item.get('mask', False)
        rgba = im.tobytes()
        body = im.getchannel('A').tobytes() if mask else b''.join(rgba[i:i + 4][::-1] for i in range(0, len(rgba), 4))
        assets[name] = struct.pack('<8s4I', b'MPAMASK1' if mask else b'MPASSET1', im.width, im.height, len(body), zlib.crc32(body)) + body
    if sum(len(data) for data in payloads.values()) > 10 * 1024 * 1024:
        raise ValueError('Theme resources exceed 10 MiB')
    if resources:
        body = b''.join(records)
        payloads['resources/catalog.mpr'] = struct.pack('<8s4I', b'MPRSRC1\0', identity, len(records), len(body), zlib.crc32(body)) + body
    return payloads, assets
