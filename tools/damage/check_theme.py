"""Source check for the suite theme on the DovahDamage tab. Exit 1 on any finding.

- DHUB-213 (merge cut 1): the tab is DovahHub's own (web/modules/damage) and uses DovahHub's kit, web/theme, which
  DovahHub's tests pin. The module folder holds no theme/ copy of its own any more.
- The kit is never injected by this tab: DovahHub loads only the CSS directly in the module folder, and
  its own page already links the kit and maps the --dv-* tokens to the open DovahHub theme. So the only
  top-level stylesheet is damage.css, and it doesn't @import the kit.
- damage.css has no colour of its own (no #hex, rgb(), hsl() or colour names) and sets no --dv-* token,
  so DovahHub's theme recolours the tab. The one exception is the kit's documented hook for a mod's own
  CJK subset: --dv-font-zh, --dv-font-ja and --dv-font-ko.
- damage.js draws with the kit's classes and none of the old ones.
"""

from __future__ import annotations

import pathlib
import re
import sys

# tools/damage/check_theme.py in DovahHub: the repository is two folders up
ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
MODULE = ROOT / "web" / "modules" / "damage"
HUB_THEME = ROOT / "web" / "theme"
FONT_HOOKS = {"--dv-font-zh", "--dv-font-ja", "--dv-font-ko"}
COLOUR_NAMES = r"\b(white|black|red|green|blue|yellow|orange|purple|grey|gray|gold|silver|brown|pink)\b"
OLD_CLASSES = ["ddmg__tile", "ddmg__tiles", "ddmg__item", "ddmg__name", "ddmg__figures", "hearth-filter-chip",
               "ddmg__section", "ddmg__dim"]
# dv-stat--health is put together from 'dv-stat--' and the bar's kind
KIT_CLASSES = ["dv-tabs", "dv-tab", "dv-kicker", "dv-stat", "dv-stat__label", "dv-stat__value", "dv-stat__bar", "dv-stat--", "kind: 'health'",
               "dv-setting-row", "dv-setting-row__label", "dv-setting-row__value"]


def main() -> int:
    findings: list[str] = []
    if (MODULE / "theme").exists():
        findings.append("web/modules/damage/theme: a copy of the kit; the tab uses DovahHub's own, web/theme")
    if not (HUB_THEME / "dovah-theme.css").exists():
        findings.append("web/theme/dovah-theme.css: missing; DovahHub's page links the kit the tab draws with")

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
    print(f"theme check: {len(findings)} findings")
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
