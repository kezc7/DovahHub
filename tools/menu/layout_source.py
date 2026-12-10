"""Source check: no DovahMenu code reads a field that sits somewhere else on SE than on AE.

One DovahMenu.dll runs on Skyrim SE and AE, built with ENABLE_SKYRIM_SE and ENABLE_SKYRIM_AE (and not VR), so
CommonLibSSE-NG defines EXCLUSIVE_SKYRIM_FLAT and ENABLE_SKYRIM_AE. In this library six types have members that
moved between SE and AE:
  - ControlMap declares its direct members at AE's offsets in this build, which are wrong on SE;
  - UserEvents' input-context numbers are AE's (kMarketplace is inserted), so every context after kLockpicking is
    one off on SE, and ControlMap's InputContextID is the same enum;
  - TES, BGSSaveLoadManager, CombatController and InterfaceStrings keep their moved members in RUNTIME_DATA
    blocks, reached through accessors that pick the offset for the running game.
So for those six types DovahMenu may only call GetSingleton and the runtime accessors (GetRuntimeData,
GetRuntimeData2, GetAERuntimeData, GetVRRuntimeData), and may not name an input-context number. Anything else
fails here. DovahMenu uses none of the six today (12 Nov 2026). The same rule as DovahWorks'
tests/layout-source.cjs, for this library's way of splitting layouts.

Run: python tests/layout_source.py
"""
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[1]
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


# 1. The build: one DLL for SE and AE, without VR. If that changes, so do the layouts this check assumes.
build_line = '--skyrim_se=y --skyrim_ae=y --skyrim_vr=n'
for file in ('xmake.lua', 'scripts/deploy.ps1'):
    if build_line not in (root / file).read_text(encoding='utf-8'):
        problems.append(f'{file}: no longer configures "{build_line}"; check which layouts the six types use in the new build')

# 2. The library: each header still splits its layout by build flag or by runtime accessor.
include = root / 'lib/commonlibsse-ng/include/RE'
if not include.is_dir():
    problems.append('lib/commonlibsse-ng is needed (git submodule update --init): the check reads its headers')
else:
    for type_name, header in TYPES.items():
        path = include / header
        if not path.is_file():
            problems.append(f'lib/commonlibsse-ng/include/RE/{header} is missing: see what changed for {type_name}')
            continue
        text = path.read_text(encoding='utf-8', errors='replace')
        if not re.search(r'#\s*if(?:n?def)?\b[^\n]*\b(?:ENABLE_SKYRIM_AE|EXCLUSIVE_SKYRIM_\w+|SKYRIM_CROSS_VR|ENABLE_SKYRIM_VR)\b', text) and \
                not re.search(r'RelocateMember|RUNTIME_\w*ACCESSOR\w*|POINTER_ACCESSOR\w*', text):
            problems.append(f'{header} no longer splits {type_name} by runtime: take it off this list, or see what changed')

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

# 4. DovahMenu's own sources (third_party is other teams' code, checked there).
sources = sorted(p for d in ('src', 'include') for p in (root / d).rglob('*') if p.suffix in ('.cpp', '.h'))
if len(sources) < 30:
    problems.append(f'the source walk found only {len(sources)} files')
uses = []
for path in sources:
    text = path.read_text(encoding='utf-8', errors='replace')
    name = path.relative_to(root).as_posix()
    problems += scan(name, text)
    uses += [f'{t} ({name})' for t in TYPES if re.search(rf'\bRE::{t}\b', stripped(text))]
# Today DovahMenu uses none of the six; a new use is fine through the accessors, and shows here.
for problem in problems:
    print(problem)
summary = ', '.join(uses) if uses else 'none of them'
print(f'layout source check: {"failed, " + str(len(problems)) + " finding(s)" if problems else "passed"}; '
      f'{len(sources)} source files; of the six types whose members move between SE and AE, DovahMenu uses {summary}; '
      f'{caught} of {len(planted_bad)} planted bad cases caught, {passed} of {len(planted_good)} safe forms let through')
sys.exit(1 if problems else 0)
