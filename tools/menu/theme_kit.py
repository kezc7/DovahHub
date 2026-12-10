"""The suite theme kit (views/hub/theme/) is DovahHub's, copied unchanged: its CSS and fonts must match the
hashes pinned here, from the DovahHub commit they were copied from, so a copy that drifts fails the build.
The page must link the kit before its own stylesheet, and hub.css must not redefine the kit's tokens.

To take a newer kit: copy web/theme/dovah-theme.css and web/theme/fonts/ from that DovahHub commit
(git -C ../DovahHub show <commit>:web/theme/<file>), then update PINNED_FROM and the hashes. deploy.ps1 runs it."""
from pathlib import Path
import hashlib
import re
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
view = root / 'Data/Magelight/DovahMenu/views/hub'
PINNED_FROM = '61ddbbd'
PINNED = {
    'dovah-theme.css': 'ad38a0c64e9c32eb7e128f921fc71a327e9db5a96ce2169daf47ba2f37717814',
    'fonts/BarlowCondensed-Regular.ttf': '583cec5da3b84bc4dc7c9c72e2a565c94d34e431518b19d7e250b7830ad5f996',
    'fonts/BarlowCondensed-Medium.ttf': '262bd143292ce479ee0cd09a42b47ab173fca8e9c6eb5ed0b5c8a845bc371d17',
    'fonts/BarlowCondensed-SemiBold.ttf': '7b619d14bc2327509a9ef32b0890f709626f7ecc9ff61191c2a4314c5499d2d9',
    'fonts/OFL-BarlowCondensed.txt': '186d750eb496a4c17a76385f82be6aea2ac1cf2de074a811d63786cf374ea73f',
}
CRLF, LF = bytes([13, 10]), bytes([10])
problems, notes = [], []
for name, expected in PINNED.items():
    path = view / 'theme' / name
    if not path.exists():
        problems.append(f'theme/{name} is missing')
        continue
    data = path.read_bytes()
    if name.endswith('.css'):
        data = data.replace(CRLF, LF)  # pinned with LF line endings, as DovahHub pins it
    if hashlib.sha256(data).hexdigest() != expected:
        problems.append(f'theme/{name} is not DovahHub {PINNED_FROM}\'s copy (copy it unchanged, or re-pin)')
    try:
        head = subprocess.run(['git', '-C', str(root.parent / 'DovahHub'), 'show', f'HEAD:web/theme/{name}'],
                              capture_output=True, check=True).stdout
        if name.endswith('.css'):
            head = head.replace(CRLF, LF)
        if head != data:
            notes.append(f'note: DovahHub HEAD has a newer theme/{name} than {PINNED_FROM} (not a failure)')
    except (OSError, subprocess.CalledProcessError):
        pass

page = (view / 'index.html').read_text(encoding='utf-8')
links = re.findall(r'<link rel="stylesheet" href="([^"]+)"', page)
if links[:2] != ['theme/dovah-theme.css', 'hub.css']:
    problems.append(f'index.html must link theme/dovah-theme.css, then hub.css (it links {links})')
own = (view / 'hub.css').read_text(encoding='utf-8')
redefined = sorted(set(re.findall(r'(--dv-[\w-]+)\s*:', own)) - {'--dv-font-zh', '--dv-font-ja', '--dv-font-ko'})
if redefined:
    problems.append(f'hub.css redefines the kit\'s tokens {", ".join(redefined)} (change a token only where the kit says so)')
if re.search(r'@font-face\s*\{[^}]*Barlow', own):
    problems.append('hub.css loads Barlow Condensed itself: the kit does')

for line in notes + problems:
    print(line)
print(f'theme kit: {"failed, " + str(len(problems)) + " finding(s)" if problems else f"DovahHub {PINNED_FROM}, unchanged; linked first; no tokens redefined"}')
sys.exit(1 if problems else 0)
