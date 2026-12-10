"""The bundled CJK fonts are subsets (tools/subset_cjk.py). Reads each OpenType cmap directly, with no
fontTools: every character of its language's catalogue must be in it,
so a catalogue change without rebuilt fonts fails here. scripts/deploy.ps1 runs it before building.
"""
import os
import re
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'tools'))
import subset_cjk as fonts  # noqa: E402  (its fontTools imports are only used when building)


def cmap_of(path):
    """A lookup for the font's Unicode cmap: format 12 when present, else format 4."""
    data = open(path, 'rb').read()
    assert data[:4] == b'OTTO', f'{os.path.basename(path)} is an OpenType CFF font'
    tables = struct.unpack_from('>H', data, 4)[0]
    cmap = None
    for i in range(tables):
        tag, _, offset, _ = struct.unpack_from('>4sIII', data, 12 + 16 * i)
        if tag == b'cmap':
            cmap = offset
    assert cmap is not None, f'{os.path.basename(path)} has a cmap table'
    full = bmp = None
    for i in range(struct.unpack_from('>H', data, cmap + 2)[0]):
        platform, encoding, offset = struct.unpack_from('>HHI', data, cmap + 4 + 8 * i)
        sub = cmap + offset
        form = struct.unpack_from('>H', data, sub)[0]
        if platform in (0, 3) and form == 12:
            full = sub
        elif platform in (0, 3) and form == 4 and bmp is None:
            bmp = sub
    if full is not None:
        groups = [struct.unpack_from('>III', data, full + 16 + 12 * i)
                  for i in range(struct.unpack_from('>I', data, full + 12)[0])]
        return len(data), lambda code: any(start <= code <= end for start, end, _ in groups)
    assert bmp is not None, f'{os.path.basename(path)} has a Unicode cmap'
    segments = struct.unpack_from('>H', data, bmp + 6)[0] // 2
    ends = bmp + 14
    starts = ends + segments * 2 + 2
    deltas = starts + segments * 2
    ranges = deltas + segments * 2

    def has(code):
        for i in range(segments):
            end = struct.unpack_from('>H', data, ends + i * 2)[0]
            if code > end:
                continue
            start = struct.unpack_from('>H', data, starts + i * 2)[0]
            if code < start:
                return False
            delta = struct.unpack_from('>h', data, deltas + i * 2)[0]
            offset = struct.unpack_from('>H', data, ranges + i * 2)[0]
            if offset:
                glyph = struct.unpack_from('>H', data, ranges + i * 2 + offset + (code - start) * 2)[0]
                if glyph == 0:
                    return False
            else:
                glyph = code
            return (glyph + delta) & 0xFFFF != 0
        return False
    return len(data), has


def main():
    failures = []
    css = open(os.path.join(fonts.VIEW, 'hub.css'), encoding='utf-8').read()
    families = {'zh-CN': 'DovahChinese', 'ja': 'DovahJapanese', 'ko': 'DovahKorean'}
    for variant, (source, language, _) in fonts.VARIANTS.items():
        name = fonts.subset_name(variant)
        path = os.path.join(fonts.FONTS, name)
        if not os.path.exists(path):
            failures.append(f'{name} is missing: run tools/subset_cjk.py')
            continue
        size, has = cmap_of(path)
        if size >= 2 * 1024 * 1024:
            failures.append(f'{name} is {size:,} bytes: a subset, not the full 16 MB font, belongs here')
        lacking = sorted(c for c in fonts.needed(language) - fonts.SYSTEM_DRAWN if not has(c))
        if lacking:
            failures.append(f'{name} lacks {" ".join(f"U+{c:04X}" for c in lacking)} from the {language} catalogue or '
                            f'the page: run tools/subset_cjk.py')
        if not re.search(r'font-family:\s*' + families[language] + r';\s*src:\s*url\(["\']\.\./\.\./fonts/' + re.escape(name), css):
            failures.append(f'hub.css does not load {name} as {families[language]}')
        if os.path.exists(os.path.join(fonts.FONTS, source)):
            failures.append(f'the full {source} is in the shipped fonts folder')
    if not os.path.exists(os.path.join(fonts.FONTS, 'OFL-NotoSansCJK.txt')):
        failures.append('OFL-NotoSansCJK.txt must ship beside the Noto subsets')
    for failure in failures:
        print('FAIL fonts: ' + failure)
    if not failures:
        print('fonts: three CJK subsets cover their catalogues; hub.css loads them; '
              'no full font shipped; OFL text present')
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main())
