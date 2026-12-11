r"""Builds DovahDamage's fonts from the catalogue (locales/*.json), so they hold only what is shown.

python tools/subset_fonts.py [--check]

Overlay labels (scaleform/fonts, embedded in DovahDamage.swf by DovahDamage.swfml):
  DovahDamage Latin   Barlow Condensed SemiBold, the Polish and Turkish label letters
  DovahDamage SC/JP/KR  Noto Sans CJK, the Chinese, Japanese and Korean labels
English, French, German, Italian and Spanish labels keep the game's $EverywhereBoldFont.

DovahHub tab and settings (Data/PrismaUI/views/DovahHub/modules/damage/fonts):
  DovahDamage SC/JP/KR  Noto Sans CJK, that language's whole catalogue, the language names, ASCII,
  Latin-1 and common punctuation, as DovahHub's own subsets hold.

Sources, under the SIL Open Font License 1.1 with no Reserved Font Name; each subset is renamed, as
the licence asks of modified versions, and the OFL text sits beside it:
  Noto Sans CJK 2.004 Regular (OTF), https://github.com/notofonts/noto-cjk, from DOVAH_CJK_FONTS (the folder
  that holds them; they stay out of git)
  Barlow Condensed SemiBold, https://github.com/jpt/barlow, from DOVAH_LATIN_FONT or the suite theme kit's
  copy in this repository (Data/PrismaUI/views/DovahHub/modules/damage/theme/fonts)
The sources' SHA-256 are checked below. Writes fonts/manifest.json with each subset's characters
and hash; tools/check_translations.py fails when the catalogue needs a character a subset lacks.
Development only: needs fontTools 4.55.3. --check reports what would change and writes nothing.
"""
from __future__ import annotations

import hashlib
import io
import json
import os
import re
import sys
from pathlib import Path

# DHUB-213: in DovahHub the feature is src/features/damage and its page web/modules/damage; the manifest keeps
# DovahDamage's own paths for the page fonts (tools/damage/check_translations.py maps them)
REPO = Path(__file__).resolve().parent.parent.parent
ROOT = REPO / 'src' / 'features' / 'damage'
LOCALES = ROOT / 'locales'
OVERLAY = ROOT / 'scaleform' / 'fonts'
SWFML = ROOT / 'scaleform' / 'movie' / 'DovahDamage.swfml'
PAGE = REPO / 'web' / 'modules' / 'damage' / 'fonts'
CJK_SOURCES = Path(os.environ.get('DOVAH_CJK_FONTS', 'NotoSansCJK-2.004'))  # the sources' folder: set DOVAH_CJK_FONTS
LATIN_SOURCE = Path(os.environ.get('DOVAH_LATIN_FONT', str(REPO / 'web' / 'theme' / 'fonts' / 'BarlowCondensed-SemiBold.ttf')))

SOURCES = {
    'sc': (CJK_SOURCES / 'NotoSansCJKsc-Regular.otf', '2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b'),
    'jp': (CJK_SOURCES / 'NotoSansCJKjp-Regular.otf', '68a3fc98800b2a27b371f2fb79991daf3633bd89309d4ffaa6946fd587f375b5'),
    'kr': (CJK_SOURCES / 'NotoSansCJKkr-Regular.otf', '6bcb2a0703aa137e874fc2dffa85f6c21ba9a67fa329e81b8c801663af7e992a'),
    'latin': (LATIN_SOURCE, '7b619d14bc2327509a9ef32b0890f709626f7ecc9ff61191c2a4314c5499d2d9'),
}
# swfml font id: (source, family name, languages whose labels it draws)
OVERLAY_FONTS = {
    'DovahDamageLatin': ('latin', 'DovahDamage Latin', ['pl', 'tr']),
    'DovahDamageSC': ('sc', 'DovahDamage SC', ['zh-CN']),
    'DovahDamageJP': ('jp', 'DovahDamage JP', ['ja']),
    'DovahDamageKR': ('kr', 'DovahDamage KR', ['ko']),
}
# file stem: (source, family name, language)
PAGE_FONTS = {
    'DovahDamage-SC': ('sc', 'DovahDamage SC', 'zh-CN'),
    'DovahDamage-JP': ('jp', 'DovahDamage JP', 'ja'),
    'DovahDamage-KR': ('kr', 'DovahDamage KR', 'ko'),
}
NATIVE_NAMES = ['English', 'Français', 'Deutsch', 'Italiano', 'Español', 'Polski', 'Türkçe', '简体中文', '日本語', '한국어']
BLOCKS = [(0x0020, 0x007E), (0x00A0, 0x00FF), (0x2010, 0x2027), (0x2030, 0x205E), (0x3000, 0x303F),
          (0x30FB, 0x30FC), (0xFF01, 0xFF65)]


def catalogue(code: str) -> dict[str, str]:
    return json.loads((LOCALES / f'{code}.json').read_text(encoding='utf-8'))


def label_characters(codes: list[str]) -> str:
    chars = set()
    for code in codes:
        for key, value in catalogue(code).items():
            if key.startswith('label.'):
                chars.update(value)
    chars.discard(' ')
    return ''.join(sorted(chars))


def page_characters(code: str) -> str:
    chars = set()
    for value in catalogue(code).values():
        chars.update(value)
    for name in NATIVE_NAMES:
        chars.update(name)
    for first, last in BLOCKS:
        chars.update(chr(c) for c in range(first, last + 1))
    return ''.join(sorted(c for c in chars if not c.isspace() or c == ' '))


def source_font(variant: str) -> Path:
    path, digest = SOURCES[variant]
    if not path.is_file():
        sys.exit(f'{path} is missing; set DOVAH_CJK_FONTS or DOVAH_LATIN_FONT')
    actual = hashlib.sha256(path.read_bytes()).hexdigest()
    if actual != digest:
        sys.exit(f'{path} is not the expected file (SHA-256 {actual})')
    return path


def subset(variant: str, family: str, text: str) -> bytes:
    from fontTools import subset as ftsubset
    from fontTools.ttLib import TTFont

    options = ftsubset.Options()
    options.layout_features = []
    options.hinting = False
    options.name_IDs = [0, 1, 2, 3, 4, 5, 6, 13, 14]
    options.notdef_outline = True
    font = TTFont(str(source_font(variant)), recalcTimestamp=False)
    subsetter = ftsubset.Subsetter(options)
    subsetter.populate(text=text)
    subsetter.subset(font)
    # a modified version gets its own name
    postscript = family.replace(' ', '-')
    names = font['name']
    for record in list(names.names):
        if record.nameID in (1, 3, 4, 6, 16, 17):
            names.removeNames(nameID=record.nameID)
    for platform, encoding, language in ((3, 1, 0x409), (1, 0, 0)):
        names.setName(family, 1, platform, encoding, language)
        names.setName('Regular', 2, platform, encoding, language)
        names.setName(f'{postscript};subset', 3, platform, encoding, language)
        names.setName(family, 4, platform, encoding, language)
        names.setName(postscript, 6, platform, encoding, language)
    if 'CFF ' in font:
        cff = font['CFF '].cff
        cff.fontNames = [postscript]
        top = cff.topDictIndex[0]
        top.FullName = family
        top.FamilyName = family
    out = io.BytesIO()
    font.save(out)
    return out.getvalue()


def write_swfml(glyphs: dict[str, str]) -> str:
    rows = [f'      <font id="{font_id}" import="../fonts/{font_id}.{"ttf" if OVERLAY_FONTS[font_id][0] == "latin" else "otf"}" glyphs="{chars}" />'
            for font_id, chars in glyphs.items()]
    return '\n'.join([
        '<?xml version="1.0" encoding="utf-8"?>',
        '<!-- tools/subset_fonts.py writes this: the label fonts the game\'s $EverywhereBoldFont can\'t stand in for -->',
        '<movie width="1280" height="720" framerate="60">',
        '  <background color="#000000" alpha="0" />',
        '  <frame>',
        '    <library>',
        *rows,
        '    </library>',
        '  </frame>',
        '</movie>',
        '',
    ])


def main() -> int:
    check = '--check' in sys.argv
    planned: dict[Path, bytes] = {}
    manifest = {'overlay': {}, 'page': {}}
    glyphs = {}
    for font_id, (variant, family, codes) in OVERLAY_FONTS.items():
        chars = label_characters(codes)
        glyphs[font_id] = chars
        name = f'{font_id}.{"ttf" if variant == "latin" else "otf"}'
        data = subset(variant, family, chars + ' ')
        planned[OVERLAY / name] = data
        manifest['overlay'][font_id] = {'file': f'scaleform/fonts/{name}', 'family': family, 'languages': codes,
                                        'characters': chars, 'sha256': hashlib.sha256(data).hexdigest()}
    for stem, (variant, family, code) in PAGE_FONTS.items():
        chars = page_characters(code)
        data = subset(variant, family, chars)
        planned[PAGE / f'{stem}.otf'] = data
        manifest['page'][stem] = {'file': f'Data/PrismaUI/views/DovahHub/modules/damage/fonts/{stem}.otf', 'family': family,
                                  'language': code, 'characters': chars, 'sha256': hashlib.sha256(data).hexdigest()}
    planned[SWFML] = write_swfml(glyphs).encode('utf-8')
    planned[OVERLAY / 'manifest.json'] = (json.dumps(manifest, ensure_ascii=False, indent=2) + '\n').encode('utf-8')
    # the licences as the repository already has them: Noto's with the overlay's fonts and the page's, Barlow's
    # with the overlay's (DHUB-213: in DovahHub it ships with the theme kit, web/theme/fonts, not beside the page)
    for licence, source in (('OFL-NotoSansCJK.txt', OVERLAY), ('OFL-BarlowCondensed.txt', LATIN_SOURCE.parent)):
        text = (source / licence).read_bytes()
        planned[OVERLAY / licence] = text
        if licence == 'OFL-NotoSansCJK.txt':
            planned[PAGE / licence] = text
    def same(path: Path, data: bytes) -> bool:
        if not path.is_file():
            return False
        current = path.read_bytes()
        # git may check text files out with CRLF
        if path.suffix in ('.json', '.swfml', '.txt'):
            return current.replace(b'\r\n', b'\n') == data.replace(b'\r\n', b'\n')
        return current == data

    changed = [path for path, data in planned.items() if not same(path, data)]
    for path in changed:
        print(('would write ' if check else 'wrote ') + path.relative_to(REPO).as_posix())
        if not check:
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(planned[path])
    if not changed:
        print('fonts are up to date')
    return 1 if check and changed else 0


if __name__ == '__main__':
    sys.exit(main())
