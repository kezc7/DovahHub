r"""Builds DovahHub's Chinese, Japanese and Korean fonts: Noto Sans CJK cut down to the characters
the page shows in that language.

python tools/subset_cjk.py [--source <folder>] [--check]

Each subset holds that language's catalogue (web/locales/<code>.json), every language's native
name (the Language setting lists them all), the non-ASCII characters the page writes itself
(web/index.html and web/*.js), printable ASCII and Latin-1, and the common punctuation, fullwidth
and CJK symbol blocks. Names from the game, mods and the player are not in the catalogue, so the
page falls back to the system's fonts for anything outside the subset. Run this again whenever the
catalogue changes; tests/cjk-fonts.cjs fails until the fonts cover it.

The sources are Noto Sans CJK 2.004 Regular (OTF) from https://github.com/notofonts/noto-cjk under
the SIL Open Font License 1.1 (no Reserved Font Name). They are 48 MB, so they stay out of git:
name the folder that holds them with DOVAH_CJK_FONTS or --source; their SHA-256 are checked below. --check only reports what each subset would hold and
whether the shipped files cover it. Development only: needs fontTools 4.55.3
(`python -m fontTools.subset`).
"""
import argparse, glob, hashlib, json, os, re, sys, unicodedata

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WEB = os.path.join(ROOT, 'web')
FONTS = os.path.join(WEB, 'fonts')
SOURCES = os.environ.get('DOVAH_CJK_FONTS', '')  # the Noto Sans CJK 2.004 folder; --source overrides it
# variant: (source file, catalogue language, SHA-256 of the source)
VARIANTS = {
    'sc': ('NotoSansCJKsc-Regular.otf', 'zh-CN', '2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b'),
    'jp': ('NotoSansCJKjp-Regular.otf', 'ja', '68a3fc98800b2a27b371f2fb79991daf3633bd89309d4ffaa6946fd587f375b5'),
    'kr': ('NotoSansCJKkr-Regular.otf', 'ko', '6bcb2a0703aa137e874fc2dffa85f6c21ba9a67fa329e81b8c801663af7e992a'),
}
BLOCKS = [
    (0x0020, 0x007E),  # printable ASCII: digits, Latin letters, key names
    (0x00A0, 0x00FF),  # Latin-1: middle dot, multiplication sign, accented letters
    (0x2010, 0x2027),  # dashes, quotes, bullets, ellipsis
    (0x2030, 0x205E),  # per mille, primes, single angle quotes
    (0x2190, 0x21FF),  # arrows
    (0x3000, 0x303F),  # CJK symbols and punctuation
    (0x30FB, 0x30FC),  # katakana middle dot and long vowel mark
    (0xFF01, 0xFF65),  # fullwidth forms and halfwidth punctuation
]


def subset_name(variant):
    return f'NotoSansCJK{variant}-Regular-subset.otf'


def catalogue(language):
    with open(os.path.join(WEB, 'locales', language + '.json'), encoding='utf-8') as file:
        return json.load(file)


def native_names():
    """The Language setting's own names for each language, from web/i18n.js."""
    text = open(os.path.join(WEB, 'i18n.js'), encoding='utf-8').read()
    names = re.findall(r"\['[A-Za-z-]+', '((?:[^'\\]|\\.)*)'\]", text)
    if len(names) != 10:
        sys.exit(f'web/i18n.js: expected 10 languages, found {len(names)}')
    return [json.loads('"' + name + '"') for name in names]


def page_characters():
    """Non-ASCII characters the page writes itself (arrows, separators, symbols)."""
    chars = set()
    for path in [os.path.join(WEB, 'index.html')] + glob.glob(os.path.join(WEB, '*.js')):
        text = open(path, encoding='utf-8').read()
        chars.update(c for c in text if ord(c) > 0x7E and not c.isspace())
        # Escaped in the source but drawn on the page.
        chars.update(chr(int(code, 16)) for code in re.findall(r'\\u([0-9a-fA-F]{4})', text))
    return {c for c in chars if not (0xD800 <= ord(c) <= 0xDFFF)}


def needed(language):
    """Characters the subset must have: the catalogue and the native names (the test checks these)."""
    chars = set()
    for text in catalogue(language).values():
        chars.update(text)
    for name in native_names():
        chars.update(name)
    # Spaces and invisible format characters (a zero-width space) draw no glyph.
    return {ord(c) for c in chars if not c.isspace() and unicodedata.category(c) != 'Cf'}


def wanted(language):
    codes = needed(language) | {ord(c) for c in page_characters()} | {0x20, 0xA0, 0x3000}
    for first, last in BLOCKS:
        codes.update(range(first, last + 1))
    return sorted(codes)


def missing_from(path, codes):
    from fontTools.ttLib import TTFont
    cmap = TTFont(path, lazy=True).getBestCmap()
    return [c for c in codes if c not in cmap]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--source', default=SOURCES, help='folder holding the Noto Sans CJK Regular OTF files')
    ap.add_argument('--check', action='store_true', help='report coverage of the shipped subsets; write nothing')
    args = ap.parse_args()
    if not args.check and not (args.source and os.path.isdir(args.source)):
        sys.exit('No Noto Sans CJK 2.004 sources: set DOVAH_CJK_FONTS (or pass --source) to the folder holding '
                 + ', '.join(name for name, _, _ in VARIANTS.values()))
    failed = False
    for variant, (source_name, language, digest) in VARIANTS.items():
        codes = wanted(language)
        target = os.path.join(FONTS, subset_name(variant))
        if not args.check:
            source = os.path.join(args.source, source_name)
            actual = hashlib.sha256(open(source, 'rb').read()).hexdigest()
            if actual != digest:
                sys.exit(f'{source}: SHA-256 {actual} is not the Noto Sans CJK 2.004 file this script expects')
            from fontTools import subset
            options = subset.Options()
            options.layout_features = ['*']      # keep locl and the other shaping features
            options.name_IDs = ['*']              # keep the copyright and licence records
            options.name_languages = ['*']
            options.notdef_outline = True
            options.recalc_timestamp = False      # the same input gives the same file
            options.drop_tables += ['DSIG']        # a signature no longer matches a subset
            font = subset.load_font(source, options)
            subsetter = subset.Subsetter(options)
            subsetter.populate(unicodes=codes)
            subsetter.subset(font)
            os.makedirs(FONTS, exist_ok=True)
            subset.save_font(font, target, options)
        missing = missing_from(target, codes) if os.path.exists(target) else codes
        # Block code points the source font itself lacks are fine; catalogue characters are not.
        must = needed(language)
        lacking = sorted(c for c in missing if c in must)
        size = os.path.getsize(target) if os.path.exists(target) else 0
        print(f'{subset_name(variant)}: {language}, {len(codes)} code points asked, {size:,} bytes'
              + (f'; MISSING catalogue characters: {"".join(map(chr, lacking))}' if lacking else ''))
        failed |= bool(lacking)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
