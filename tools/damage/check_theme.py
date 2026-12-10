"""Source check for the suite theme on the DovahDamage tab. Exit 1 on any finding.

- modules/damage/theme/ holds DovahHub's kit unchanged: dovah-theme.css and the Barlow Condensed fonts
  with their licence, at pinned hashes (DovahHub 61ddbbd).
- The kit is never injected by this tab: DovahHub loads only the CSS directly in the module folder, and
  its own page already links the kit and maps the --dv-* tokens to the open DovahHub theme. So the only
  top-level stylesheet is damage.css, and it doesn't @import the kit.
- damage.css has no colour of its own (no #hex, rgb(), hsl() or colour names) and sets no --dv-* token,
  so DovahHub's theme recolours the tab. The one exception is the kit's documented hook for a mod's own
  CJK subset: --dv-font-zh, --dv-font-ja and --dv-font-ko.
- damage.js draws with the kit's classes and none of the old ones.
"""

from __future__ import annotations

import hashlib
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
MODULE = ROOT / "Data" / "PrismaUI" / "views" / "DovahHub" / "modules" / "damage"
THEME = MODULE / "theme"
HUB_THEME = ROOT.parent / "DovahHub" / "web" / "theme"

# DovahHub 61ddbbd; the CSS hashed with LF line endings, the fonts as they are
PINNED = {
    "dovah-theme.css": "ad38a0c64e9c32eb7e128f921fc71a327e9db5a96ce2169daf47ba2f37717814",
    "fonts/BarlowCondensed-Regular.ttf": "583cec5da3b84bc4dc7c9c72e2a565c94d34e431518b19d7e250b7830ad5f996",
    "fonts/BarlowCondensed-Medium.ttf": "262bd143292ce479ee0cd09a42b47ab173fca8e9c6eb5ed0b5c8a845bc371d17",
    "fonts/BarlowCondensed-SemiBold.ttf": "7b619d14bc2327509a9ef32b0890f709626f7ecc9ff61191c2a4314c5499d2d9",
    "fonts/OFL-BarlowCondensed.txt": "186d750eb496a4c17a76385f82be6aea2ac1cf2de074a811d63786cf374ea73f",
}
FONT_HOOKS = {"--dv-font-zh", "--dv-font-ja", "--dv-font-ko"}
COLOUR_NAMES = r"\b(white|black|red|green|blue|yellow|orange|purple|grey|gray|gold|silver|brown|pink)\b"
OLD_CLASSES = ["ddmg__tile", "ddmg__tiles", "ddmg__item", "ddmg__name", "ddmg__figures", "hearth-filter-chip",
               "ddmg__section", "ddmg__dim"]
# dv-stat--health is put together from 'dv-stat--' and the bar's kind
KIT_CLASSES = ["dv-tabs", "dv-tab", "dv-kicker", "dv-stat", "dv-stat__label", "dv-stat__value", "dv-stat__bar", "dv-stat--", "kind: 'health'",
               "dv-setting-row", "dv-setting-row__label", "dv-setting-row__value"]


def digest(path: pathlib.Path, text: bool) -> str:
    data = path.read_bytes()
    if text:
        data = data.replace(b"\r\n", b"\n")
    return hashlib.sha256(data).hexdigest()


def main() -> int:
    findings: list[str] = []
    for name, expected in PINNED.items():
        path = THEME / name
        if not path.exists():
            findings.append(f"theme/{name}: missing; copy it from DovahHub's web/theme/")
            continue
        if digest(path, name.endswith(".css")) != expected:
            findings.append(f"theme/{name}: not DovahHub 61ddbbd's copy; take DovahHub's, don't edit it here")
        hub = HUB_THEME / name
        if hub.exists() and digest(hub, name.endswith(".css")) != digest(path, name.endswith(".css")):
            findings.append(f"theme/{name}: differs from DovahHub's web/theme copy; copy it over and update the pinned hash")

    top_css = sorted(p.name for p in MODULE.glob("*.css"))
    if top_css != ["damage.css"]:
        findings.append(f"module folder: stylesheets {top_css}; DovahHub injects every one, so only damage.css may be there")

    css = (MODULE / "damage.css").read_text(encoding="utf-8")
    code = re.sub(r"/\*.*?\*/", "", css, flags=re.S)
    if re.search(r"@import", code):
        findings.append("damage.css: @import; DovahHub's page already has the kit")
    for match in re.finditer(r"#[0-9a-fA-F]{3,8}\b|\b(rgba?|hsla?)\(\s*\d", code):
        findings.append(f"damage.css:{code.count(chr(10), 0, match.start()) + 1}: a colour of its own ({match.group(0)}); use a --dv-* token")
    for match in re.finditer(r":\s*[^;{}]*" + COLOUR_NAMES, code, flags=re.I):
        line = code.count("\n", 0, match.start()) + 1
        findings.append(f"damage.css:{line}: a named colour ({match.group(1)}); use a --dv-* token")
    for match in re.finditer(r"(--dv-[a-z0-9-]+)\s*:", code):
        if match.group(1) not in FONT_HOOKS:
            findings.append(f"damage.css:{code.count(chr(10), 0, match.start()) + 1}: sets {match.group(1)}; DovahHub's theme owns the tokens")

    js = (MODULE / "damage.js").read_text(encoding="utf-8")
    for name in OLD_CLASSES:
        if re.search(r"['\" ]" + re.escape(name) + r"['\" ]", js) or re.search(r"\." + re.escape(name) + r"\b", css):
            findings.append(f"damage.js/css: old class {name}; the kit's classes replace it")
    for name in KIT_CLASSES:
        if name not in js:
            findings.append(f"damage.js: doesn't use {name}")

    for finding in findings:
        print(finding)
    print(f"theme check: kit {len(PINNED)} files, {len(findings)} findings")
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
