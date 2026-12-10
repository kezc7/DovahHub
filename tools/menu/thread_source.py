"""Game-thread rule, checked in the source. Neither of SKSE's task queues can be trusted to reach the game
thread (in some load orders AddTask and AddUITask both run on workers), so no game work goes through them:
it goes through GameThread, which wraps the suite's frame pump (third_party/dovahhub/DovahGameThread.h,
copied unchanged from a pinned DovahHub commit). Also checks that the pump is installed at kPostLoad and
that the game thread is never judged by RE::Main's threadID."""
from pathlib import Path
import hashlib
import re
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
problems = []
for path in sorted([*root.glob('src/**/*.cpp'), *root.glob('src/**/*.h'), *root.glob('include/**/*.h')]):
    rel = path.relative_to(root).as_posix()
    for number, line in enumerate(path.read_text(encoding='utf-8').splitlines(), 1):
        code = line.split('//', 1)[0]
        if re.search(r'\bAdd(UI)?Task\s*\(', code):
            problems.append(f'{rel}:{number}: an SKSE task queue for game work (use GameThread::Run or GameThread::Queue)')
        if re.search(r'threadID\s*[=!]=|[=!]=\s*[^;]*threadID', code):
            problems.append(f'{rel}:{number}: the game thread judged by RE::Main\'s threadID (use GameThread::On)')

game_thread = (root / 'src/plugin/GameThread.cpp').read_text(encoding='utf-8')
if '#include "dovahhub/DovahGameThread.h"' not in game_thread:
    problems.append('src/plugin/GameThread.cpp: must use dovahhub/DovahGameThread.h')
main = (root / 'src/plugin/main.cpp').read_text(encoding='utf-8')
if not re.search(r'kPostLoad:\s*(//[^\n]*\n\s*)*DovahMenu::GameThread::Install\(\)', main):
    problems.append('src/plugin/main.cpp: GameThread::Install() must run at kPostLoad')

# Each shared header is pinned to the DovahHub commit it was copied from, so DovahHub's later edits never
# break this check. To take a newer copy: git -C ../DovahHub show <commit>:src/api/<file> > the file, then
# update that file's commit and hash here (SHA-256 of the file with LF line ends). DovahGameThread.h is
# DHUB-123's (the fallback never runs game work off the game thread); DovahHub_API.h stays at the copy
# DovahMenu was built with, since nothing DovahMenu uses changed in it.
PINNED = {
    'DovahGameThread.h': ('025314d', '46f138d65685ca4a6ea261d4d7317c0b1418a2a89a16b6259f300b48be6c342d'),
    'DovahHub_API.h': ('429628b', '05d3191953f413b86128c3be12ade1320a71b19acf293daa5baa04ac072c8900'),
}
PINNED_FROM = ', '.join(f'{name} {commit}' for name, (commit, _) in PINNED.items())
CRLF, LF = bytes([13, 10]), bytes([10])
notes = []
for name, (commit, expected) in PINNED.items():
    ours = root / 'third_party/dovahhub' / name
    if not ours.exists():
        problems.append(f'third_party/dovahhub/{name} is missing')
        continue
    text = ours.read_bytes().replace(CRLF, LF)
    if hashlib.sha256(text).hexdigest() != expected:
        problems.append(f'third_party/dovahhub/{name} is not DovahHub {commit}\'s copy (copy it unchanged, or re-pin)')
    # Information only: DovahHub's committed header has moved on since the pin.
    try:
        head = subprocess.run(['git', '-C', str(root.parent / 'DovahHub'), 'show', f'HEAD:src/api/{name}'],
                              capture_output=True, check=True).stdout.replace(CRLF, LF)
        if head != text:
            notes.append(f'note: DovahHub HEAD has a newer {name} than {commit} (not a failure)')
    except (OSError, subprocess.CalledProcessError):
        pass


def body(text, signature):
    """The braces-matched body of the first function whose header matches signature (a regex), or ''."""
    match = re.search(signature, text)
    if not match:
        return ''
    start = text.index('{', match.end())
    depth = 0
    for i in range(start, len(text)):
        depth += {'{': 1, '}': -1}.get(text[i], 0)
        if depth == 0:
            return text[start:i + 1]
    return ''


# DMN-44: the registry's lock is released before the hub hears of a change, and the hub's refresh is queued,
# never run inline: a refresh reads the registry again, and a second lock on one thread freezes the game.
registry = (root / 'src/plugin/Registry.cpp').read_text(encoding='utf-8')
calls = [m.start() for m in re.finditer(r'Hub::CatalogChanged\(\)', registry)]
changed = body(registry, r'API::Result\s+Changed\s*\(')
if len(calls) != 1 or 'Hub::CatalogChanged()' not in changed or 'g_mutex' in changed:
    problems.append('src/plugin/Registry.cpp: Hub::CatalogChanged() only from Changed(), which runs with g_mutex released')
for name in ('Register', 'Unregister', 'Edit'):
    mutation = body(registry, rf'API::Result\s+{name}\s*\(')
    lock_scope = body(mutation, r'\[&\]\s*' if name != 'Edit' else r'^\{\s*')
    if ('g_mutex' not in lock_scope or 'Changed(' in lock_scope or
            'Changed(' not in mutation.replace(lock_scope, '') or 'g_mutex' in mutation.replace(lock_scope, '')):
        problems.append(f'src/plugin/Registry.cpp: {name}() must notify after releasing g_mutex')
for name in ('SetEnabled', 'SetHotkey', 'SetText'):
    mutation = body(registry, rf'API::Result\s+{name}\s*\(')
    if 'return Edit(' not in mutation or 'g_mutex' in mutation:
        problems.append(f'src/plugin/Registry.cpp: {name}() must use Edit() to change the entry and notify')
hub = (root / 'src/plugin/Hub.cpp').read_text(encoding='utf-8')
catalog = body(hub, r'void\s+CatalogChanged\s*\(\s*\)')
if 'GameThread::Queue(' not in catalog or 'GameThread::Run(' in catalog:
    problems.append('src/plugin/Hub.cpp: CatalogChanged() must queue its refresh (GameThread::Queue), never run it inline')

# DMN-54: only the queued job's lifetime clears g_posted. A second clear could release a newer job's flag.
input_source = (root / 'src/plugin/Input.cpp').read_text(encoding='utf-8')
timer = body(input_source, r'g_clock\s*=\s*new std::thread\(')
posted_cleanup = body(timer, r'~Posted\(\)')
if ('g_posted = false;' not in posted_cleanup or timer.count('g_posted = false;') != 1 or
        'GameThread::Queue("the input tick", [posted = std::make_shared<Posted>()]' not in timer):
    problems.append('src/plugin/Input.cpp: the queued input tick must clear g_posted once when its capture is destroyed')

# DMN-51: a settings change from DovahHub's onRequest refreshes the page and DovahHub's block at the next frame.
settings = (root / 'src/plugin/Settings.cpp').read_text(encoding='utf-8')
apply = body(settings, r'Json\s+Apply\s*\(')
queued = ''.join(body(apply[m.start():], r'GameThread::Queue\(') for m in re.finditer(r'GameThread::Queue\(', apply))
if not apply or 'HubLink::Refresh()' not in queued or re.search(r'HubLink::Refresh\(\)', apply.replace(queued, '')):
    problems.append('src/plugin/Settings.cpp: Apply() must queue HubLink::Refresh() (it runs inside DovahHub\'s onRequest)')

for note in notes:
    print(note)
for problem in problems:
    print(problem)
print(f'game-thread source check: {"failed, " + str(len(problems)) + " finding(s)" if problems else f"no SKSE task queue for game work; the frame pump is installed at kPostLoad; headers pinned to DovahHub {PINNED_FROM}"}')
sys.exit(1 if problems else 0)
