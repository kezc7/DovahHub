"""Game-thread rule for the list of mod menus (src/features/menu), checked in the source. Neither of SKSE's task
queues can be trusted to reach the game thread (in some load orders AddTask and AddUITask both run on workers), so no
game work goes through them: it goes through the list's GameThread, which wraps DovahHub's own frame pump
(src/api/DovahGameThread.h). DHUB-214: built into DovahHub, the pump is DovahHub's (installed by DovahHub at
kPostLoad), so the list's GameThread::Install does nothing, and the shared headers are DovahHub's own: no pins.
Also checks that the game thread is never judged by RE::Main's threadID. DovahHub's scripts/release.ps1 runs it."""
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[2]
menu = root / 'src/features/menu'
problems = []
for path in sorted([*menu.glob('**/*.cpp'), *menu.glob('**/*.h')]):
    rel = path.relative_to(root).as_posix()
    for number, line in enumerate(path.read_text(encoding='utf-8').splitlines(), 1):
        code = line.split('//', 1)[0]
        if re.search(r'\bAdd(UI)?Task\s*\(', code):
            problems.append(f'{rel}:{number}: an SKSE task queue for game work (use GameThread::Run or GameThread::Queue)')
        if re.search(r'threadID\s*[=!]=|[=!]=\s*[^;]*threadID', code):
            problems.append(f'{rel}:{number}: the game thread judged by RE::Main\'s threadID (use GameThread::On)')

game_thread = (menu / 'GameThread.cpp').read_text(encoding='utf-8')
if '#include "api/DovahGameThread.h"' not in game_thread:
    problems.append('src/features/menu/GameThread.cpp: must use DovahHub\'s api/DovahGameThread.h')
feature = (menu / 'Feature.cpp').read_text(encoding='utf-8')
if 'GameThread::Install' in feature:
    problems.append('src/features/menu/Feature.cpp: the pump is DovahHub\'s; the list installs none of its own')
if not (root / 'src/api/DovahGameThread.h').is_file():
    problems.append('src/api/DovahGameThread.h is missing')
notes = []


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
registry = (menu / 'Registry.cpp').read_text(encoding='utf-8')
calls = [m.start() for m in re.finditer(r'Hub::CatalogChanged\(\)', registry)]
changed = body(registry, r'API::Result\s+Changed\s*\(')
if len(calls) != 1 or 'Hub::CatalogChanged()' not in changed or 'g_mutex' in changed:
    problems.append('src/features/menu/Registry.cpp: Hub::CatalogChanged() only from Changed(), which runs with g_mutex released')
for name in ('Register', 'Unregister', 'Edit'):
    mutation = body(registry, rf'API::Result\s+{name}\s*\(')
    lock_scope = body(mutation, r'\[&\]\s*' if name != 'Edit' else r'^\{\s*')
    if ('g_mutex' not in lock_scope or 'Changed(' in lock_scope or
            'Changed(' not in mutation.replace(lock_scope, '') or 'g_mutex' in mutation.replace(lock_scope, '')):
        problems.append(f'src/features/menu/Registry.cpp: {name}() must notify after releasing g_mutex')
for name in ('SetEnabled', 'SetHotkey', 'SetText'):
    mutation = body(registry, rf'API::Result\s+{name}\s*\(')
    if 'return Edit(' not in mutation or 'g_mutex' in mutation:
        problems.append(f'src/features/menu/Registry.cpp: {name}() must use Edit() to change the entry and notify')
hub = (menu / 'Hub.cpp').read_text(encoding='utf-8')
catalog = body(hub, r'void\s+CatalogChanged\s*\(\s*\)')
if 'GameThread::Queue(' not in catalog or 'GameThread::Run(' in catalog:
    problems.append('src/features/menu/Hub.cpp: CatalogChanged() must queue its refresh (GameThread::Queue), never run it inline')

# DMN-54: only the queued job's lifetime clears g_posted. A second clear could release a newer job's flag.
input_source = (menu / 'Input.cpp').read_text(encoding='utf-8')
timer = body(input_source, r'g_clock\s*=\s*new std::thread\(')
posted_cleanup = body(timer, r'~Posted\(\)')
if ('g_posted = false;' not in posted_cleanup or timer.count('g_posted = false;') != 1 or
        'GameThread::Queue("the input tick", [posted = std::make_shared<Posted>()]' not in timer):
    problems.append('src/features/menu/Input.cpp: the queued input tick must clear g_posted once when its capture is destroyed')

# DMN-51: a settings change from DovahHub's onRequest refreshes the page and DovahHub's block at the next frame.
settings = (menu / 'Settings.cpp').read_text(encoding='utf-8')
apply = body(settings, r'Json\s+Apply\s*\(')
queued = ''.join(body(apply[m.start():], r'GameThread::Queue\(') for m in re.finditer(r'GameThread::Queue\(', apply))
if not apply or 'HubLink::Refresh()' not in queued or re.search(r'HubLink::Refresh\(\)', apply.replace(queued, '')):
    problems.append('src/features/menu/Settings.cpp: Apply() must queue HubLink::Refresh() (it runs inside DovahHub\'s onRequest)')

for note in notes:
    print(note)
for problem in problems:
    print(problem)
print(f'game-thread source check: {"failed, " + str(len(problems)) + " finding(s)" if problems else "no SKSE task queue for game work; the list runs on DovahHub's frame pump"}')
sys.exit(1 if problems else 0)
