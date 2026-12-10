"""Builds the Chinese, Japanese and Korean fonts the DLL draws posters with: Noto Sans CJK cut down to the characters
Keepsakes shows in that language. From DovahWheel's tools/subset_cjk.py (same author and licence), reading our
catalogue instead of a page's locales.js.

    python tools/keepsakes/fonts/subset_cjk.py --source <folder with NotoSansCJK{sc,jp,kr}-Regular.otf>
    python tools/keepsakes/fonts/subset_cjk.py --check        (the release script: fails when a subset misses a character)

Each subset holds its language's catalogue text (tools/localization/catalog.txt), printable ASCII and Latin-1, and the
common punctuation, fullwidth and CJK symbol blocks. A poster draws only catalogue text and numbers, never a name
from the game, so nothing else is needed. Run it again whenever the catalogue changes.

The sources are Noto Sans CJK 2.004 Regular (OTF), https://github.com/notofonts/noto-cjk, under the SIL Open Font
License 1.1 (no Reserved Font Name); their SHA-256 are checked. Latin-script languages use Barlow Condensed (OFL),
shipped whole. Development only: needs fontTools (`python -m fontTools.subset` 4.55.3).
"""
import argparse
import hashlib
import os
import sys

# DHUB-217: inside DovahHub: the fonts are src/features/keepsakes/data/fonts (shipped as SKSE/Plugins/DovahHubKeepsakes/fonts)
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
FONTS = os.path.join(ROOT, "src", "features", "keepsakes", "data", "fonts")
CATALOGUE = os.path.join(ROOT, "tools", "keepsakes", "localization", "catalog.txt")
CODES = ["en", "fr", "de", "it", "es", "pl", "tr", "zh-CN", "ja", "ko"]
# variant: (source file, catalogue language, SHA-256 of the source)
VARIANTS = {
    "sc": ("NotoSansCJKsc-Regular.otf", "zh-CN", "2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b"),
    "jp": ("NotoSansCJKjp-Regular.otf", "ja", "68a3fc98800b2a27b371f2fb79991daf3633bd89309d4ffaa6946fd587f375b5"),
    "kr": ("NotoSansCJKkr-Regular.otf", "ko", "6bcb2a0703aa137e874fc2dffa85f6c21ba9a67fa329e81b8c801663af7e992a"),
}
BLOCKS = [
    (0x0020, 0x007E),  # printable ASCII: digits, Latin letters
    (0x00A0, 0x00FF),  # Latin-1
    (0x2010, 0x2027),  # dashes, quotes, bullets, ellipsis
    (0x3000, 0x303F),  # CJK symbols and punctuation
    (0x30FB, 0x30FC),  # katakana middle dot and long vowel mark
    (0xFF01, 0xFF65),  # fullwidth forms and halfwidth punctuation
]


def subset_name(variant):
    return f"NotoSansCJK{variant}-Regular-subset.otf"


def catalogue_text(language):
    column = CODES.index(language)
    out = []
    for line in open(CATALOGUE, encoding="utf-8").read().splitlines():
        if line and not line.startswith("#"):
            out.append(line.split("|")[column])
    return out


def needed(language):
    return {ord(c) for text in catalogue_text(language) for c in text if not c.isspace()}


def wanted(language):
    codes = needed(language) | {0x20}
    for first, last in BLOCKS:
        codes.update(range(first, last + 1))
    return sorted(codes)


def missing(path, codes):
    from fontTools.ttLib import TTFont
    cmap = TTFont(path, lazy=True).getBestCmap()
    return [c for c in codes if c not in cmap]


def main():
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    ap = argparse.ArgumentParser()
    ap.add_argument("--source", help="folder holding the Noto Sans CJK Regular OTF files")
    ap.add_argument("--check", action="store_true", help="report coverage of the shipped subsets; write nothing")
    args = ap.parse_args()
    failed = False
    for variant, (source_name, language, digest) in VARIANTS.items():
        codes = wanted(language)
        target = os.path.join(FONTS, subset_name(variant))
        if not args.check:
            if not args.source:
                sys.exit("--source is required to build the subsets")
            source = os.path.join(args.source, source_name)
            actual = hashlib.sha256(open(source, "rb").read()).hexdigest()
            if actual != digest:
                sys.exit(f"{source}: SHA-256 {actual} is not the Noto Sans CJK 2.004 file this script expects")
            from fontTools import subset
            options = subset.Options()
            options.layout_features = ["*"]
            options.name_IDs = ["*"]           # keep the copyright and licence records
            options.name_languages = ["*"]
            options.notdef_outline = True
            options.recalc_timestamp = False   # the same input gives the same file
            options.drop_tables += ["DSIG"]
            font = subset.load_font(source, options)
            subsetter = subset.Subsetter(options)
            subsetter.populate(unicodes=codes)
            subsetter.subset(font)
            os.makedirs(FONTS, exist_ok=True)
            subset.save_font(font, target, options)
        lacking = sorted(c for c in (missing(target, codes) if os.path.exists(target) else codes) if c in needed(language))
        size = os.path.getsize(target) if os.path.exists(target) else 0
        print(f"{subset_name(variant)}: {language}, {len(codes)} code points asked, {size:,} bytes"
              + (f'; MISSING catalogue characters: {"".join(map(chr, lacking))}' if lacking else ""))
        failed |= bool(lacking)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
