"""Builds the hub page's Chinese, Japanese and Korean fonts: Noto Sans CJK cut down to the characters
DovahMenu itself shows in that language.

python tools/subset_cjk.py --source <folder with NotoSansCJK{sc,jp,kr}-Regular.otf> [--check]

Each subset holds the language's catalogue (web/menu/locales/<code>.json), the
characters the page writes itself
(hub.js, hub.css, index.html), printable ASCII and Latin-1, and the common punctuation, fullwidth and
CJK symbol blocks. Mod names come from other mods and may be any characters, so
the page falls back to Windows' own CJK fonts for anything outside the subset (hub.css). Run it again
whenever a catalogue changes; tests/font_coverage.py, which deploy.ps1 runs, fails until the fonts
cover the catalogues.

The sources are Noto Sans CJK 2.004 Regular (OTF) from https://github.com/notofonts/noto-cjk, under
the SIL Open Font License 1.1 (OFL-NotoSansCJK.txt beside the fonts). Their SHA-256 are checked
below; they are not kept in the repository. The approach follows DovahWheel's tools/subset_cjk.py.
--check only reports coverage of the shipped subsets. Development only: needs fontTools 4.55.3.
"""
import argparse, hashlib, json, os, re, sys

# DHUB-214: inside DovahHub, the list's page is web/menu (its fonts and locales beside it)
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ASSETS = os.path.join(ROOT, 'web', 'menu')
FONTS = os.path.join(ASSETS, 'fonts')
LOCALES = os.path.join(ASSETS, 'locales')
VIEW = ASSETS
# variant: (source file, catalogue language, SHA-256 of the source)
VARIANTS = {
    'sc': ('NotoSansCJKsc-Regular.otf', 'zh-CN', '2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b'),
    'jp': ('NotoSansCJKjp-Regular.otf', 'ja', '68a3fc98800b2a27b371f2fb79991daf3633bd89309d4ffaa6946fd587f375b5'),
    'kr': ('NotoSansCJKkr-Regular.otf', 'ko', '6bcb2a0703aa137e874fc2dffa85f6c21ba9a67fa329e81b8c801663af7e992a'),
}
BLOCKS = [
    (0x0020, 0x007E),  # printable ASCII: digits, Latin letters, key names
    (0x00A0, 0x00FF),  # Latin-1: ·, ×, accented letters in other languages' names
    (0x2010, 0x2027),  # dashes, quotes, bullets, ellipsis
    (0x2030, 0x205E),  # per mille, primes, ‹ ›
    (0x2190, 0x21FF),  # arrows (key caps, navigation hints)
    (0x25A0, 0x25FF),  # geometric shapes (the ◆ ornaments)
    (0x3000, 0x303F),  # CJK symbols and punctuation
    (0x30FB, 0x30FC),  # katakana middle dot and long vowel mark
    (0xFF01, 0xFF65),  # fullwidth forms and halfwidth punctuation
]
LANGUAGES = ['en', 'fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko']
# Characters the catalogues use that Noto Sans CJK does not have at all, so no subset can hold them; the
# page draws them from a system font (as it did with the full fonts). A build fails if any other needed
# character is missing from the source, so this list cannot hide a gap.
SYSTEM_DRAWN = {0x2726}  # ✦ (favourites)


def subset_name(variant):
    return f'NotoSansCJK{variant}-Regular-subset.otf'


def catalogue(language):
    with open(os.path.join(LOCALES, language + '.json'), encoding='utf-8') as f:
        return json.load(f)


def native_names():
    """Language names the page lists: none since 0.5.0 (the language follows DovahHub or the game)."""
    return []


def page_characters():
    """Non-ASCII characters the page writes itself."""
    chars = set()
    for name in ('hub.js', 'hub.css', 'index.html'):
        text = open(os.path.join(VIEW, name), encoding='utf-8').read()
        chars.update(c for c in text if ord(c) > 0x7E and not c.isspace())
    return chars


def needed(language):
    """What the subset must contain: the language's catalogue."""
    chars = set()
    for value in catalogue(language).values():
        chars.update(value)
    for name in native_names():
        chars.update(name)
    return {ord(c) for c in chars if not c.isspace()}


def wanted(language):
    """What is asked for: the needed characters, the page's own symbols and the common blocks. A page
    symbol that Noto lacks (an emoji, a dingbat) is drawn from a system font instead."""
    codes = set(needed(language)) | {ord(c) for c in page_characters()} | {0x20}
    for first, last in BLOCKS:
        codes.update(range(first, last + 1))
    return sorted(codes)


def missing(path, codes):
    from fontTools.ttLib import TTFont
    cmap = TTFont(path, lazy=True).getBestCmap()
    return [c for c in codes if c not in cmap]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--source', help='folder holding the Noto Sans CJK 2.004 Regular OTF files')
    ap.add_argument('--check', action='store_true', help='report coverage of the shipped subsets; write nothing')
    args = ap.parse_args()
    failed = False
    for variant, (source_name, language, digest) in VARIANTS.items():
        codes = wanted(language)
        target = os.path.join(FONTS, subset_name(variant))
        if not args.check:
            if not args.source:
                sys.exit('--source is required to build the subsets')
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
        absent = missing(target, codes) if os.path.exists(target) else codes
        # Block code points the font itself lacks are fine; characters the page needs are not.
        need = needed(language) - SYSTEM_DRAWN
        lacking = sorted(c for c in absent if c in need)
        size = os.path.getsize(target) if os.path.exists(target) else 0
        print(f'{subset_name(variant)}: {language}, {len(codes)} code points asked, {size:,} bytes'
              + (f'; MISSING: {" ".join(f"U+{c:04X}" for c in lacking)}' if lacking else ''))
        failed |= bool(lacking)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
