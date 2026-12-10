"""Source check: the list of mod menus (src/features/menu) reads no game field at the wrong place.

DovahMenu.dll ran on SE and AE from one build, so this check kept it to the members that sit at the same place on both
(six CommonLibSSE-NG types move members between them). DHUB-214: built into DovahHub, the list is built AE-only, as
DovahHub is (xmake f --skyrim_ae=y --skyrim_se=n --skyrim_vr=n, in scripts/release.ps1): every layout it is compiled
against is the running game's, so a direct member read is right. This check now holds that premise: the release build
is AE-only, the list asks for nothing SE- or VR-only, and the scanner below still works on planted cases, so the list's
uses of the six types are shown and the SE/AE rule can be turned back on (STRICT) the day an SE build comes back.

Run: python tools/menu/layout_source.py (DovahHub's scripts/release.ps1 runs it)
"""
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[2]
STRICT = False  # True for an SE and AE build: then a direct read of a moving member fails
problems = []

TYPES = {
    'TES': 'T/TES.h',
    'BGSSaveLoadManager': 'B/BGSSaveLoadManager.h',
    'CombatController': 'C/CombatController.h',
    'ControlMap': 'C/ControlMap.h',
    'InterfaceStrings': 'I/InterfaceStrings.h',
    'UserEvents': 'U/UserEvents.h',
}
# Accessors that choose the member's offset for the running game (REL::RelocateMember and the
# RUNTIME_DATA_ACCESSOR macros), and GetSingleton itself.
SAFE = {'GetSingleton', 'GetRuntimeData', 'GetRuntimeData2', 'GetAERuntimeData', 'GetVRRuntimeData'}
# Allowed reads beyond SAFE, each added on purpose with the reason it stays put on SE and AE. None today.
ALLOWED = {}


def stripped(text):
    text = re.sub(r'/\*.*?\*/', '', text, flags=re.S)
    return re.sub(r'//[^\n]*', '', text)


def scan(name, text):
    """Findings for one source file's text (comments stripped first); [] when it's clean."""
    found = []
    text = stripped(text)
    for word in ('INPUT_CONTEXT_ID', 'InputContextID'):
        if re.search(rf'\b{word}\b', text):
            found.append(f'{name}: names {word}: input-context numbers differ between SE and AE in this build')
    for type_name in TYPES:
        if not re.search(rf'\b{type_name}\b', text):
            continue
        for match in re.finditer(rf'\bRE::{type_name}::(\w+)', text):
            if match.group(1) != 'GetSingleton':
                found.append(f'{name}: RE::{type_name}::{match.group(1)} (only GetSingleton and the runtime accessors are safe on both SE and AE)')
        if re.search(rf'(?<!RE::)\b{type_name}\b', text):
            found.append(f'{name}: {type_name} is named without RE::, so its uses can\'t be followed')
        holders = [rf'RE::{type_name}::GetSingleton\(\)']
        # a variable that holds the singleton itself (not something read from it: that goes through the line below)
        holders += [rf'\b{re.escape(m.group(1))}' for m in re.finditer(rf'(\w+)\s*(?:\{{|=)\s*RE::{type_name}::GetSingleton\(\)\s*[;}}]', text)]
        for holder in holders:
            for match in re.finditer(rf'{holder}\s*(?:->|\.)\s*(\w+)', text):
                member = match.group(1)
                if member not in SAFE and member not in ALLOWED.get(type_name, ()):
                    found.append(f'{name}: {type_name}::{member} is read directly; use GetRuntimeData(), or add it to ALLOWED with the reason it doesn\'t move')
    return found


# 1. The build: AE only, no SE and no VR. If that changes, set STRICT and check the layouts again.
build_line = '--skyrim_ae=y --skyrim_se=n --skyrim_vr=n'
if build_line not in (root / 'scripts/release.ps1').read_text(encoding='utf-8'):
    problems.append(f'scripts/release.ps1: no longer configures "{build_line}"; set STRICT and see which layouts the six types use')
if not re.search(r"set_policy\('package.requires_lock', true\)", (root / 'xmake.lua').read_text(encoding='utf-8')):
    problems.append('xmake.lua: CommonLibSSE-NG must come from the locked package (xmake-requires.lock)')

# 2. Nothing SE- or VR-only in the list's code: an AE-only build has no such runtime to ask about.
# 3. The scanner catches what it should (planted cases), and lets the safe forms through.
planted_bad = {
    'direct ControlMap member': 'void F() { RE::ControlMap::GetSingleton()->enabledControls.set(x); }',
    'TES member through a variable': 'void F() { auto* tes = RE::TES::GetSingleton(); auto* w = tes->worldSpace; }',
    'TES member through braces': 'void F() { const auto* tes{ RE::TES::GetSingleton() }; tes->deadCount; }',
    'a static other than GetSingleton': 'void F() { RE::ControlMap::InputContext c; }',
    'an input-context number': 'void F() { auto id = RE::UserEvents::INPUT_CONTEXT_ID::kFavor; }',
    'the type without RE::': 'using RE::TES; void F() { TES::GetSingleton(); }',
}
planted_good = {
    'the runtime accessor': 'void F() { auto& data = RE::ControlMap::GetSingleton()->GetRuntimeData(); data.enabledControls; }',
    'a variable and the accessor': 'void F() { auto* tes = RE::TES::GetSingleton(); tes->GetRuntimeData2(); }',
    'a comment only': '// RE::ControlMap::GetSingleton()->enabledControls\n/* RE::TES */ void F() {}',
}
caught = passed = 0
for label, code in planted_bad.items():
    if scan(label, code):
        caught += 1
    else:
        problems.append(f'the scanner missed a planted case: {label}')
for label, code in planted_good.items():
    if (found := scan(label, code)):
        problems.append(f'the scanner flagged a safe form ({label}): {found[0]}')
    else:
        passed += 1

# 4. The list's sources.
sources = sorted(p for p in (root / 'src/features/menu').rglob('*') if p.suffix in ('.cpp', '.h'))
if len(sources) < 30:
    problems.append(f'the source walk found only {len(sources)} files')
uses = []
for path in sources:
    text = path.read_text(encoding='utf-8', errors='replace')
    name = path.relative_to(root).as_posix()
    found = scan(name, text)
    if STRICT:
        problems += found
    if re.search(r'\bREL::Module::(IsSE|IsVR)\b|\bSKYRIM_SUPPORT_VR\b|\bENABLE_SKYRIM_(SE|VR)\b', stripped(text)):
        problems.append(f'{name}: asks about SE or VR, which the AE-only build never runs on')
    uses += [f'{t} ({name})' for t in TYPES if re.search(rf'\bRE::{t}\b', stripped(text))]
# Today the list uses none of the six; a use shows here.
for problem in problems:
    print(problem)
summary = ', '.join(uses) if uses else 'none of them'
print(f'layout source check: {"failed, " + str(len(problems)) + " finding(s)" if problems else "passed"}; AE-only build; '
      f'{len(sources)} source files; of the six types whose members move between SE and AE, the list uses {summary}; '
      f'{caught} of {len(planted_bad)} planted bad cases caught, {passed} of {len(planted_good)} safe forms let through')
sys.exit(1 if problems else 0)
