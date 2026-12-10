"""The list's page (web/menu) uses DovahHub's own theme kit (web/theme, served beside it as ../theme): no copy of its
own since DHUB-214 (merge cut 2), so there is nothing to pin. The page must link the kit before its own stylesheet,
and hub.css must not redefine the kit's tokens. DovahHub's scripts/release.ps1 runs it."""
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[2]
view = root / 'web/menu'
problems = []
if not (root / 'web/theme/dovah-theme.css').is_file():
    problems.append('web/theme/dovah-theme.css is missing')
if (view / 'theme').exists():
    problems.append('web/menu/theme: the list uses DovahHub\'s kit (../theme), not a copy of its own')
page = (view / 'index.html').read_text(encoding='utf-8')
links = re.findall(r'<link rel="stylesheet" href="([^"]+)"', page)
if links[:2] != ['../theme/dovah-theme.css', 'hub.css']:
    problems.append(f'index.html must link ../theme/dovah-theme.css, then hub.css (it links {links})')
kit = (root / 'web/theme/dovah-theme.css').read_text(encoding='utf-8') if not problems[:1] else ''
own = (view / 'hub.css').read_text(encoding='utf-8')
redefined = sorted(set(re.findall(r'(--dv-[\w-]+)\s*:', own)) - {'--dv-font-zh', '--dv-font-ja', '--dv-font-ko'})
if redefined:
    problems.append(f'hub.css redefines the kit\'s tokens {", ".join(redefined)} (change a token only where the kit says so)')
if re.search(r'@font-face\s*\{[^}]*Barlow', own):
    problems.append('hub.css loads Barlow Condensed itself: the kit does')

for line in problems:
    print(line)
print(f'theme kit: {"failed, " + str(len(problems)) + " finding(s)" if problems else "DovahHub's own kit, linked first; no tokens redefined"}')
sys.exit(1 if problems else 0)
