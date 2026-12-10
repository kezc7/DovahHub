#!/usr/bin/env python3
"""Translation coverage for DovahDamage. Exits 1 on any finding, so the release build stops.

Checks every language in locales/ against locales/en.json: missing or extra keys, empty values,
values still identical to English, English words left inside a translation, placeholders that
don't match, a value copied from another key, label letters the overlay can't draw, and characters
the tab's Chinese, Japanese or Korean font lacks (scaleform/fonts/manifest.json). Then it
scans the tab page, the DLL sources and the overlay script for user-facing text written outside
the catalogue.

    python tools/damage/check_translations.py           findings and a count per language
    python tools/damage/check_translations.py --counts  the count table only

DHUB-213 (merge cut 1): the feature is DovahHub's src/features/damage, its page web/modules/damage. The font
manifest keeps DovahDamage's own paths (its hashes are checked); located() maps them into DovahHub.
"""
from __future__ import annotations

import json
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent.parent
ROOT = REPO / 'src' / 'features' / 'damage'
LOCALES = ROOT / 'locales'
PAGE = REPO / 'web' / 'modules' / 'damage'


def located(file: str) -> Path:
    """A path as DovahDamage's repository had it, where it is in DovahHub."""
    page = 'Data/PrismaUI/views/DovahHub/modules/damage/'
    return PAGE / file[len(page):] if file.startswith(page) else ROOT / file
LANGUAGES = ['en', 'fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko']
CJK = {'zh-CN', 'ja', 'ko'}

# Words a translation may share with English: names, game terms and true cognates.
NAMES = {'dovahdamage', 'npc', 'npcs', 'dps'}
SHARED_WORDS = {
    'fr': {'arsenal', 'style', 'arcade', 'animation', 'arc', 'minimal', 'distance', 'total', 'long', 'combat', 'orange', 'corrections', 'records', 'poison',
           'version', 'impact', 'impacts', 'type', 'cyan'},
    'de': {'arsenal', 'arcade', 'animation', 'arm', 'torso', 'minimal', 'min', 'marker', 'orange', 'frost', 'version', 'cyan', 'gold'},
    # Italian uses 'record' for a best
    'it': {'arcade', 'torso', 'min', 'record'},
    'es': {'arsenal', 'arcade', 'torso', 'min'},
    'pl': {'min'},
    # Turkish 'can' is health
    'tr': {'min', 'can'},
}
# Values that are right when they read the same as English, by language and key.
SAME_AS_ENGLISH = {
    # DDA-45: DPS is the gaming term in every language
    '*': {'unit.times', 'page.dps', 'label.dps'},
    'fr': {'page.arsenal', 'page.styleTitle', 'page.style', 'style.Arcade', 'animation.Arc', 'animation.Minimal', 'setting.sAnimation', 'page.records', 'unit.seconds', 'unit.ms', 'setting.sPoisonColour',
           'colour.orange', 'colour.cyan'},
    'de': {'page.arsenal', 'style.Arcade', 'label.arm', 'label.torso', 'animation.Minimal', 'setting.sAnimation', 'unit.seconds', 'unit.ms', 'setting.sFrostColour',
           'colour.orange', 'colour.cyan', 'colour.gold'},
    'it': {'style.Arcade', 'label.torso', 'unit.seconds', 'unit.ms'},
    'es': {'page.arsenal', 'style.Arcade', 'label.torso', 'unit.seconds', 'unit.ms', 'group.General'},
    'pl': {'unit.seconds', 'unit.ms'},
    'tr': {'unit.ms'},
    # a full stop is their decimal mark too
    'zh-CN': {'page.numberGroup', 'page.decimalMark'},
    'ja': {'page.numberGroup', 'page.decimalMark'},
    'ko': {'page.numberGroup', 'page.decimalMark'},
}
# Keys whose English values match each other may share a translation too; these pairs differ in
# English but are allowed to read the same in a language.
SHARED_VALUES = {
    ('page.followers', 'setting.bShowFollowerDamage'),
    ('page.follower', 'page.followers'),
    ('page.follower', 'setting.bShowFollowerDamage'),
    ('page.taken', 'setting.bShowDamageTakenByPlayer'),
}

# Every font $EverywhereBoldFont can be mapped to has these: the stock English, Polish, Russian,
# Japanese and Chinese fonts and Edge UI's (see the README's fonts section).
SHARED_LABEL_LETTERS = set('ABCDEFGHIJKLMNOPQRSTUVWXYZ ' 'ÀÁÂÃÄÅÆÇÈÉÊËÌÍÎÏÐÑÒÓÔÕÖØÙÚÛÜÝÞ')
# Languages whose labels use a font embedded in the overlay, by the swfml font id.
EMBEDDED_LABEL_FONT = {'pl': 'DovahDamageLatin', 'tr': 'DovahDamageLatin', 'zh-CN': 'DovahDamageSC',
                       'ja': 'DovahDamageJP', 'ko': 'DovahDamageKR'}

# Literals the scan sees that are never shown to the player, with the reason.
CODE_NOT_SHOWN = {
    # INI sections and values, also the catalogue's keys
    'General', 'Display', 'HitMarker', 'Float', 'Arc', 'Pop', 'Fade', 'Minimal', 'Off',
    # proper names: the mod, the tab, the language names DovahHub lists in each language's own spelling
    'DovahDamage', 'English',
    # DHUB-213: the tab's and its settings' title inside DovahHub, which DovahHub's page translates with its own
    # catalogue (web/locales, "Damage")
    'Damage', 'Français', 'Deutsch', 'Italiano', 'Español', 'Polski', 'Türkçe', '简体中文', '日本語', '한국어',
    # older stored language names, read and written back as codes
    'simplified chinese', 'French', 'German', 'Italian', 'Spanish', 'Polish', 'Turkish', 'Chinese', 'Simplified Chinese', 'Japanese', 'Korean',
    # the date as it is stored in the save
    'of', '4E',
    # the self-test's font probe asks for a font the movie doesn't have; it's never drawn on screen
    'DovahDamage NoSuchFont',
    # the pump's names for work it runs, in the log only: the overlay's per-frame work, and the next frame's
    # settings words after a language change (DDA-28)
    "the overlay's frame",
    "DovahHub's settings in the new language",
    # the debug log's note on a merged number
    ' (merged)',
    # settings replies DovahHub only writes to its trace log
    'bad payload', 'unknown setting', 'not a number', 'out of range', 'not true or false', 'not a language',
    'unknown language', 'not a name', 'unknown animation', 'not a valid value',
    # the INI's other section names and values, also the catalogue's keys
    'Colours', 'Limits', 'Debug', 'Target', 'TargetAndType',
    # settings replies only the log shows
    'unknown aggregation', 'not a colour',
    # DDA-44: the start of Validate's reason for the thresholds' order, matched to pick the page's words
    'Damage thresholds',
    # DDA-47: the style presets' names, which are the catalogue's keys (style.<name>), the reply's refusal, and the
    # log's words for what changed a setting
    'Default', 'Arcade', 'HighContrast', 'Custom', 'unknown preset', 'Reset to defaults', 'the ', ' style',
    # the co-save record type, and words only the log shows
    'HIST', 'data loaded', 'not found', 'not registered yet',
    # places named by the off-the-game-thread log warning
    'a DovahHub request', 'the overlay update', "the overlay's counters",
    # the overlay's own names
    'DovahDamage_', 'DovahHitMarker', 'DovahDamage Latin', 'DovahDamage SC', 'DovahDamage JP', 'DovahDamage KR',
}
LOG_LINE = re.compile(r'\blog::|\blogPlacement\(|\blogger::|SKSE::log|#include|static_assert|\bassert\(|\bthrow\b|SKSEPlugin_|PluginDeclaration')


def load_catalogue(code: str) -> dict[str, str]:
    path = LOCALES / f'{code}.json'

    def no_duplicates(pairs):
        seen = {}
        for key, value in pairs:
            if key in seen:
                raise ValueError(f'{path.name}: {key} is there twice')
            seen[key] = value
        return seen

    data = json.loads(path.read_text(encoding='utf-8'), object_pairs_hook=no_duplicates)
    if not isinstance(data, dict) or not all(isinstance(v, str) for v in data.values()):
        raise ValueError(f'{path.name}: not an object of strings')
    return data


# file names such as DovahDamage.ini read the same in every language
FILE_NAME = re.compile(r"\b[\w-]+\.(?:ini|log|swf|esp)\b", re.IGNORECASE)


def words(text: str) -> list[str]:
    """Latin-script words, accented letters included, so "redémarrage" isn't read as "red"."""
    text = FILE_NAME.sub(" ", text)
    return [w.lower() for w in re.findall(r"[^\W\d_]+(?:'[^\W\d_]+)?", text) if all(ord(c) < 0x2e80 for c in w)]


def check_catalogues(findings: list[str]) -> dict[str, dict[str, int]]:
    english = load_catalogue('en')
    vocabulary = {w for value in english.values() for w in words(value) if len(w) >= 3} - NAMES
    counts = {}
    for code in LANGUAGES:
        row = dict.fromkeys(['missing', 'extra', 'empty', 'same', 'english', 'placeholders', 'copied', 'letters', 'other'], 0)
        counts[code] = row
        try:
            text = load_catalogue(code)
        except (OSError, ValueError) as error:
            findings.append(f'{code}: {error}')
            row['missing'] = len(english)
            continue

        def flag(kind: str, message: str):
            row[kind] += 1
            findings.append(f'{code}: {message}')

        for key in english:
            if key not in text:
                flag('missing', f'{key} is missing')
        for key in text:
            if key not in english:
                flag('extra', f'{key} is not in en.json')
        allowed_same = SAME_AS_ENGLISH.get('*', set()) | SAME_AS_ENGLISH.get(code, set())
        shared = NAMES | SHARED_WORDS.get(code, set())
        for key, value in text.items():
            if key not in english:
                continue
            source = english[key]
            # a no-break space is a real value (the thousands separator)
            if value == '' or (value.isspace() and value != '\u00a0'):
                flag('empty', f'{key} is empty')
                continue
            if code == 'en':
                continue
            if value == source and key not in allowed_same:
                flag('same', f'{key} is still the English "{source}"')
            elif code in CJK:
                left = [w for w in words(value) if len(w) >= 2 and w not in shared]
                if left:
                    flag('english', f'{key} has Latin words in it: {", ".join(left)}')
            else:
                left = [w for w in words(value) if w in vocabulary and w not in shared]
                if left and value != source:
                    flag('english', f'{key} has English left in it: {", ".join(left)}')
            if sorted(re.findall(r'\{\d+\}', value)) != sorted(re.findall(r'\{\d+\}', source)):
                flag('placeholders', f'{key} placeholders {re.findall(r"{\\d+}", value)} differ from English')
        if code != 'en':
            by_value: dict[str, list[str]] = {}
            for key, value in text.items():
                if key in english and len(value) > 1:
                    by_value.setdefault(value, []).append(key)
            for value, keys in by_value.items():
                for i, a in enumerate(keys):
                    for b in keys[i + 1:]:
                        if english[a] != english[b] and (a, b) not in SHARED_VALUES and (b, a) not in SHARED_VALUES:
                            flag('copied', f'{a} and {b} both read "{value}" though their English differs')
        # the location note names the four labels, so it has to use this language's words for them
        note = text.get('setting.bShowLocationLabels.note', '')
        for key in ('label.head', 'label.torso', 'label.arm', 'label.leg'):
            if text.get(key) and text[key] not in note:
                flag('other', f'setting.bShowLocationLabels.note does not name {key} "{text[key]}"')
        months = [text.get(f'month.{n}') for n in range(1, 13)]
        if None not in months and len(set(months)) != 12:
            flag('other', 'two months share a name')
        for key in ('date.format',):
            if key in text and not all(f'{{{n}}}' in text[key] for n in range(3)):
                flag('placeholders', f'{key} needs {{0}}, {{1}} and {{2}}')
        check_label_letters(code, text, flag)
    return counts


def swfml_glyphs() -> dict[str, set[str]]:
    path = ROOT / 'scaleform' / 'movie' / 'DovahDamage.swfml'
    source = path.read_text(encoding='utf-8')
    return {m.group(1): set(m.group(2)) for m in re.finditer(r'<font\s+id="([^"]+)"[^>]*?\sglyphs="([^"]*)"', source)}


def check_label_letters(code: str, text: dict[str, str], flag) -> None:
    labels = ''.join(value for key, value in text.items() if key.startswith('label.'))
    font = EMBEDDED_LABEL_FONT.get(code)
    if font is None:
        missing = sorted(set(labels) - SHARED_LABEL_LETTERS)
        where = 'the game fonts'
    else:
        missing = sorted(set(labels) - swfml_glyphs().get(font, set()) - {' '})
        where = f'the {font} font in DovahDamage.swfml'
    if missing:
        flag('letters', f'labels use {"".join(missing)}, which {where} can\'t draw')


def check_page_fonts(findings: list[str]) -> None:
    """The tab's Chinese, Japanese and Korean fonts hold every character of their language's catalogue."""
    import hashlib
    manifest = json.loads((ROOT / 'scaleform' / 'fonts' / 'manifest.json').read_text(encoding='utf-8'))
    for stem, entry in manifest.get('page', {}).items():
        path = located(entry['file'])
        if not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != entry['sha256']:
            findings.append(f'{entry["file"]} is not the font tools/subset_fonts.py made; run it again')
            continue
        needed = {c for value in load_catalogue(entry['language']).values() for c in value if not c.isspace()}
        missing = ''.join(sorted(needed - set(entry['characters'])))
        if missing:
            findings.append(f'{entry["file"]} lacks {missing}; run tools/subset_fonts.py')


def literals(line: str) -> list[str]:
    found = []
    for m in re.finditer(r'"((?:[^"\\]|\\.)*)"|\'((?:[^\'\\]|\\.)*)\'', line):
        found.append(m.group(1) if m.group(1) is not None else m.group(2))
    return found


def is_prose(literal: str) -> bool:
    """Words a player would read, as opposed to keys, class names and format codes."""
    if any(ord(c) > 0x2e7f for c in literal):
        return True
    tokens = [t.strip('.,:;!?()…·{}') for t in literal.split()]
    alpha = [t for t in tokens if re.fullmatch(r"[^\W\d_]+(?:'[^\W\d_]+)?", t)]
    if not alpha:
        return False
    spaced = literal != literal.strip() or len(literal.split()) > 1
    return spaced or alpha[0][0].isupper()


def strip_comment(line: str, marker: str) -> str:
    out, quote = [], None
    i = 0
    while i < len(line):
        c = line[i]
        if quote:
            out.append(c)
            if c == '\\' and i + 1 < len(line):
                out.append(line[i + 1])
                i += 1
            elif c == quote:
                quote = None
        elif c in '"\'':
            quote = c
            out.append(c)
        elif line.startswith(marker, i):
            break
        else:
            out.append(c)
        i += 1
    return ''.join(out)


# Sources whose strings reach the screen: the tab page, the settings, the labels, the dates and the
# overlay. Every other source is checked for game messages only.
SHOWN_SOURCES = ['core/HubSettings.cpp', 'core/Localization.cpp', 'core/Formatting.cpp', 'core/History.cpp',
                 'FightLog.cpp', 'Hub.cpp', 'Renderer.cpp', 'DamageMenu.cpp', 'scaleform/movie/DovahDamage.as']
GAME_MESSAGE = re.compile(r'DebugNotification|DebugMessageBox|CreateMessage|ConsoleLog::|PrintConsole|ShowMessageBox')


def scan_code(findings: list[str]) -> int:
    count = 0
    shown = [p for p in sorted(PAGE.glob('*.js'))] + [ROOT / p for p in SHOWN_SOURCES]
    others = [p for p in sorted(ROOT.rglob('*.cpp')) if p not in shown]
    for path in shown + others:
        everything = path in shown
        block = False
        in_log = False
        for number, raw in enumerate(path.read_text(encoding='utf-8').splitlines(), 1):
            line = raw
            if block:
                if '*/' not in line:
                    continue
                line, block = line.split('*/', 1)[1], False
            if '/*' in line and '*/' not in line.split('/*', 1)[1]:
                line, block = line.split('/*', 1)[0], True
            line = strip_comment(line, '//')
            if in_log or LOG_LINE.search(line):
                # a log call can run over several lines
                in_log = not line.rstrip().endswith(';')
                continue
            if line.strip() == "'use strict';":
                continue
            if not everything and not GAME_MESSAGE.search(line):
                continue
            for literal in literals(line):
                if literal in CODE_NOT_SHOWN or not is_prose(literal):
                    continue
                count += 1
                findings.append(f'text outside the catalogue: {path.relative_to(REPO).as_posix()}:{number}: "{literal}"')
    for path in sorted(PAGE.glob("*.html")):
        source = re.sub(r'<!--.*?-->', '', path.read_text(encoding='utf-8'), flags=re.S)
        for m in re.finditer(r'<([a-zA-Z0-9]+)([^>]*)>([^<]+)(?=<)', source):
            if re.search(r'[^\W\d_]', m.group(3)) and 'data-i18n' not in m.group(2):
                count += 1
                findings.append(f'text outside the catalogue: {path.relative_to(REPO).as_posix()}: "{m.group(3).strip()}"')
    return count


def main() -> int:
    findings: list[str] = []
    counts = check_catalogues(findings)
    check_page_fonts(findings)
    outside = scan_code(findings)
    english_keys = len(load_catalogue('en'))
    if '--counts' not in sys.argv:
        for finding in findings:
            print(finding)
        print()
    print(f'{english_keys} strings in en.json; {outside} shown strings outside the catalogue')
    columns = ['missing', 'same', 'english', 'placeholders', 'copied', 'letters', 'extra', 'empty', 'other']
    print(f'{"lang":6} ' + ' '.join(f'{c:>12}' for c in columns))
    for code in LANGUAGES:
        print(f'{code:6} ' + ' '.join(f'{counts[code][c]:>12}' for c in columns))
    if findings:
        print(f'\n{len(findings)} findings')
        return 1
    print('\nno findings')
    return 0


if __name__ == '__main__':
    sys.exit(main())
