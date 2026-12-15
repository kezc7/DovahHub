"""Translation coverage for DovahMenu's page, its DovahHub settings block and the messages the plugin shows.

Fails (exit 1) on any of:
  missing      a key in en.json that a language lacks (or a key it has that English does not)
  identical    a value equal to the English one, once proper names, key names and placeholders are removed
  english      an English word from the catalogue left inside a translation (cognates allowed per language)
  copied       a value equal to another key's value in the same language where the English values differ
  bypass       user-facing text that does not go through the catalogue: literal text in index.html,
               literal text written to the page by hub.js, literal labels in the DovahHub settings JSON,
               and catalogue keys the plugin uses (Settings::Text, error codes, the page's message line)
               that en.json lacks

Also lists, without failing, the dovahmenu.json files of the other suite mods (found under the folder
that holds this repository, or under --suite-root) whose description is English only or misses a
language: those entries show untranslated in the hub (DMN-17). --suite-strict makes them fail too.

  python tests/locale_coverage.py            the per-language counts, then every finding
  python tests/locale_coverage.py --counts   the counts only
DovahHub's scripts/release.ps1 runs it (DHUB-214).
"""
from html.parser import HTMLParser
from pathlib import Path
import json
import re
import sys

# DHUB-214: inside DovahHub: the list's page is web/menu, its code src/features/menu
root = Path(__file__).resolve().parents[2]
locales = root / 'web/menu/locales'
page = root / 'web/menu'
languages = ['fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko']

# Proper names and key or button names: they stay as written in every language. Key names match what
# the game prints for keyboard keys and controller buttons, and the text-field syntax ("Shift+B") that
# DovahMenu.ini and the plugin parse.
NAMES = {'DovahMenu', 'DovahHub', 'Magelight', 'PrismaUI', 'Skyrim', 'DovahMenu.ini', 'DovahMenu.log', 'DovahHub-Menu.ini', 'DovahHub.log',
         'Chronicle',  # DHUB-253: the other suite mod that can open on LB + X
         'Escape', 'PageUp', 'Enter', 'Esc', 'Ctrl', 'Alt', 'Shift', 'Back', 'Start', 'R3', 'LB', 'A', 'B', 'X', 'Y'}

# Words that are the usual word in that language as well as in English (each checked by hand). HUD is
# the gaming term everywhere except French, which has ATH; MOD is how Bethesda's Japanese menus write it.
COGNATES = {
    'fr': {'menu', 'menus', 'mod', 'mods', 'collection', 'interface', 'corrections', 'pause', 'possible',
           'action', 'second', 'installation', 'description', 'version', 'confirmation'},
    'de': {'mod', 'mods', 'installation', 'controller', 'hud', 'host', 'version'},
    'it': {'mod', 'menu', 'controller', 'hud', 'host'},
    'es': {'mod', 'mods', 'hud'},
    'pl': {'mod', 'menu', 'hud', 'host'},
    'tr': {'mod', 'hud'},
    'zh-CN': {'hud'}, 'ja': {'mod', 'hud'}, 'ko': {'hud'},
}
CJK = {'zh-CN', 'ja', 'ko'}

# Keys that share one translation on purpose although English uses two words.
SHARED = {
    'zh-CN': [{'close', 'off'}],  # 关闭 is both the Close button and the Off choice in Chinese interfaces
}


def load(code):
    return json.loads((locales / f'{code}.json').read_text(encoding='utf-8'))


def stripped(text):
    """The value without placeholders, names and symbols: what has to change in a translation."""
    text = re.sub(r'\{\w+\}', ' ', text)
    for name in sorted(NAMES, key=len, reverse=True):
        text = re.sub(r'(?<![A-Za-z0-9.])' + re.escape(name) + r'(?![A-Za-z0-9])', ' ', text)
    return ' '.join(re.findall(r'[^\W\d_]+', text))


def words(text):
    # three letters or more: "a", "no", "to" and "go" are words of their own in these languages
    return {w.lower() for w in re.findall(r'[^\W\d_]+', stripped(text)) if len(w) >= 3}


def latin(text):
    return {w.lower() for w in re.findall(r'[A-Za-z]{2,}', stripped(text))}


def family(key):
    """Plural forms of one message share a family: menus.one, menus.few, menus.many, menus.other."""
    return re.sub(r'\.(zero|one|two|few|many|other)$', '', key)


english = load('en')
vocabulary = set().union(*(words(v) for v in english.values()))


def language_findings(code, strings=None):
    strings = load(code) if strings is None else strings
    found = {'missing': [], 'identical': [], 'english': [], 'copied': []}
    for key in english.keys() - strings.keys():
        found['missing'].append(f'{key}: missing')
    for key in strings.keys() - english.keys():
        found['missing'].append(f'{key}: not in en.json')
    for key, source in english.items():
        text = strings.get(key)
        if not isinstance(text, str):
            continue
        if stripped(source) and stripped(text) == stripped(source) and not words(text) <= COGNATES[code]:
            found['identical'].append(f'{key}: "{text}"')
            continue
        left = (words(text) & vocabulary) | (latin(text) if code in CJK else set())
        left = sorted(left - COGNATES[code])
        if left:
            found['english'].append(f'{key}: {", ".join(left)} in "{text}"')
    by_value = {}
    for key, text in strings.items():
        if key in english:
            by_value.setdefault(text, []).append(key)
    for text, keys in by_value.items():
        keys = [k for k in keys if not any(k in group for group in SHARED.get(code, []))]
        if len({english[k] for k in keys}) > 1 and len({family(k) for k in keys}) > 1 and stripped(text):
            found['copied'].append(f'{", ".join(sorted(keys))}: all "{text}"')
    return found


class PageText(HTMLParser):
    """Literal text in index.html outside data-i18n elements, and literal user-facing attributes."""
    VOID = {'meta', 'link', 'input', 'br', 'img', 'hr'}

    def __init__(self):
        super().__init__()
        self.stack, self.found = [], []

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        for name in ('placeholder', 'title', 'aria-label', 'alt'):
            if attrs.get(name) and stripped(attrs[name]):
                self.found.append(f'index.html <{tag}> {name}="{attrs[name]}"')
        if tag not in self.VOID:
            self.stack.append((tag, 'data-i18n' in attrs))

    def handle_endtag(self, tag):
        while self.stack:
            if self.stack.pop()[0] == tag:
                break

    def handle_data(self, data):
        text = data.strip()
        if not text or any(i18n for _, i18n in self.stack) or (self.stack and self.stack[-1][0] in ('script', 'style', 'title')):
            return
        if stripped(text):
            self.found.append(f'index.html <{self.stack[-1][0] if self.stack else "?"}> text "{text}"')


def bypass_findings():
    found = []
    parser = PageText()
    parser.feed((page / 'index.html').read_text(encoding='utf-8'))
    found += parser.found

    # hub.js: literals written into the page (textContent, node() text, labels, placeholders, titles).
    script = (page / 'hub.js').read_text(encoding='utf-8')
    sinks = [r"\.textContent\s*=\s*([^;]+)", r"\bnode\('\w+',\s*([^,)]+)", r"setAttribute\('(?:aria-label|title|placeholder)',\s*([^)]+)\)",
             r"\.(?:placeholder|title)\s*=\s*([^;]+)", r"showNotice\(\s*([^,)]+)"]
    for number, line in enumerate(script.splitlines(), 1):
        for sink in sinks:
            for match in re.finditer(sink, line):
                rhs = match.group(1)
                for item in re.finditer(r"'([^'\\]*)'|`([^`]*)`", rhs):
                    literal = item.group(1) if item.group(1) is not None else item.group(2)
                    before, after = rhs[:item.start()].rstrip(), rhs[item.end():].lstrip()
                    if before.endswith('$(') and after.startswith(')'):
                        continue  # an element id
                    if before.endswith(('===', '!==')) or after.startswith(('===', '!==')):
                        continue  # compared, not shown
                    if literal.endswith('.') and after.startswith('+') and any(k.startswith(literal) for k in english):
                        continue  # the start of a catalogue key built at run time ('menus.' + plural)
                    if stripped(literal) and literal not in english:
                        found.append(f'hub.js:{number} literal "{literal}"')
                    if re.fullmatch(r'[a-z]+(\.[a-z-]+)+', literal) and literal not in english:
                        found.append(f'hub.js:{number} key "{literal}" not in en.json')

    # Native code: literal labels in the settings JSON, and every catalogue key it uses.
    sources = {p: p.read_text(encoding='utf-8') for p in (root / 'src/features/menu').rglob('*.cpp')}
    for path, text in sources.items():
        where = path.relative_to(root).as_posix()
        for match in re.finditer(r'\{\s*"(label|note|error|text|message|description)"\s*,\s*"([^"]*)"\s*\}', text):
            if stripped(match.group(2)):
                found.append(f'{where}: "{match.group(1)}" is the literal "{match.group(2)}"')
        for key in re.findall(r'Settings::Text\("([^"]+)"\)|\bText\("([^"]+)"\)', text):
            key = ''.join(key)
            if key not in english:
                found.append(f'{where}: Text("{key}"), which en.json lacks')
        if path.name in ('Settings.cpp', 'HubLink.cpp'):
            for code in re.findall(r'"(error\.[a-z-]+)"', text):
                if code not in english:
                    found.append(f'{where}: answers "{code}", which en.json lacks')
        # DMN-49: the message line is g_message.Set("<key>"...) since DMN-42 (core/PageLoads.h's PageMessage).
        # DMN-53: or Reopen("<key>"...), which sets it and opens the menu again.
        for code in re.findall(r'(?:g_message\.Set|\bReopen)\(\s*"([^"]+)"', text):
            if code not in english:
                found.append(f'{where}: shows "{code}", which en.json lacks')
    return found


# The suite's other mods, by repository folder, and the folders inside them that are build output.
SUITE = {'DovahHub': 'DovahHub', 'Chronicle': 'Chronicle', 'wayframe-pets': 'Minipets', 'DovahWheel': 'DovahWheel',
         'DovahDamage': 'DovahDamage', 'DovahWorks': 'DovahWorks', 'DovahStable': 'DovahStable', 'DovahFollowerControl': 'DFC'}
SKIP_DIRS = {'.git', 'dist', 'build', 'out', 'node_modules', '_archive', 'release', 'releases', '.xmake', 'vendor', 'third_party'}


def json_findings(meta):
    """What keeps a dovahmenu.json's text English: a plain-string description, or an object without
    every language. "zh" stands in for zh-CN, as the page reads it."""
    found = []
    for field in ('description', 'name'):
        value = meta.get(field)
        if isinstance(value, str):
            if field == 'description' and value.strip():
                found.append('description is a plain string (English only)')
            continue
        if not isinstance(value, dict):
            continue
        codes = {k.lower(): v for k, v in value.items() if isinstance(v, str) and v.strip()}
        missing = [c for c in ['en'] + languages if c.lower() not in codes and c.split('-')[0] not in codes]
        if missing:
            found.append(f'{field} has no {", ".join(missing)}')
        source = codes.get('en', '')
        same = [c for c in languages if field == 'description' and source and codes.get(c.lower(), codes.get(c.split('-')[0])) == source]
        if same:
            found.append(f'{field} is the English text in {", ".join(same)}')
    return found


def suite_findings(suite_root):
    found = []
    for folder, mod in SUITE.items():
        base = suite_root / folder
        if not base.is_dir():
            continue
        stack = [base]
        while stack:
            current = stack.pop()
            try:
                children = list(current.iterdir())
            except OSError:
                continue
            for child in children:
                if child.is_dir():
                    if child.name.lower() not in SKIP_DIRS and not child.name.startswith('.'):
                        stack.append(child)
                elif child.name.lower() == 'dovahmenu.json':
                    where = f'{mod}: {child.relative_to(suite_root).as_posix()}'
                    try:
                        meta = json.loads(child.read_text(encoding='utf-8-sig'))
                    except (OSError, ValueError) as error:
                        found.append(f'{where}: not readable JSON ({error})')
                        continue
                    found += [f'{where}: {line}' for line in json_findings(meta if isinstance(meta, dict) else {})]
    return found


def self_test():
    """The checks catch what they are for: planted gaps of each kind must be found."""
    planted = dict(load('fr'))
    planted.pop('close')
    planted['empty'] = english['empty']                                 # identical
    planted['error.key'] = 'Cette touche is unknown or reserved.'       # English left in
    planted['list'] = planted['choose']                                 # copied from another key
    found = language_findings('fr', planted)
    assert found['missing'] and found['identical'] and found['english'] and found['copied'], found
    probe = PageText()
    probe.feed('<p>Untranslated text</p><span data-i18n="close">Close</span><input placeholder="Type here">')
    assert len(probe.found) == 2, probe.found
    assert json_findings({'name': 'MiniPets', 'description': 'A pet'}) == ['description is a plain string (English only)']
    full = {code: f'text {code}' for code in ['en'] + languages}
    assert not json_findings({'name': 'MiniPets', 'description': full})
    assert not json_findings({'description': {**{k: v for k, v in full.items() if k != 'zh-CN'}, 'zh': 'zh text'}})
    assert json_findings({'description': {'en': 'A pet', 'fr': 'A pet'}})[0].startswith('description has no de')
    assert stripped('Ctrl+Shift+B · DovahMenu.ini') == '' and not latin('DovahMenuを開く') and latin('Menuを開く') == {'menu'}


def main():
    self_test()
    counts_only = '--counts' in sys.argv
    suite_root = Path(sys.argv[sys.argv.index('--suite-root') + 1]) if '--suite-root' in sys.argv else root.parent
    suite = suite_findings(suite_root)
    results = {code: language_findings(code) for code in languages}
    bypass = bypass_findings()
    kinds = ['missing', 'identical', 'english', 'copied']
    print(f'{len(english)} English messages; ' + '  '.join(f'{k}' for k in kinds) + '  (per language)')
    for code in languages:
        print(f'  {code:6}' + ''.join(f'{len(results[code][k]):>10}' for k in kinds))
    print(f'  bypass {len(bypass)} (page and plugin, all languages)')
    print(f'  suite mods: {len(suite)} dovahmenu.json findings under {suite_root} (' + ('failing' if '--suite-strict' in sys.argv else 'listed, not failing') + ')')
    for line in suite:
        print(f'suite: {line}')
    if not counts_only:
        for code in languages:
            for kind in kinds:
                for line in results[code][kind]:
                    print(f'{code} {kind}: {line}')
        for line in bypass:
            print(f'bypass: {line}')
    total = sum(len(v) for r in results.values() for v in r.values()) + len(bypass) + (len(suite) if '--suite-strict' in sys.argv else 0)
    print('locale coverage: ' + ('complete' if not total else f'{total} findings'))
    return 1 if total else 0


if __name__ == '__main__':
    sys.exit(main())
