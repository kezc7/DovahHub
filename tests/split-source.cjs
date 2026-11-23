// DHUB-195: main.cpp's included sections move into translation units of their own, a slice at a time, each as it was.
// This test pins every slice that has moved, so none drifts back into the single unit or changes on the way.
const assert = require('node:assert');
const fs = require('node:fs');
const read = file => fs.readFileSync(file, 'utf8').replace(/\r\n/g, '\n');
const main = read('src/main.cpp');

// Slice 1: what the game knows about a person (hub/People.inc -> PeopleFacts.cpp).
{
  const names = ['IsRetiredLivingPerson', 'HasTalkedToPlayer', 'RelationshipName', 'FactionRankTitle', 'HoldOf'];
  const header = read('src/PeopleFacts.h'), unit = read('src/PeopleFacts.cpp'), inc = read('src/hub/People.inc');
  assert(main.includes('#include "PeopleFacts.h"'), 'main.cpp includes the header');
  assert(unit.startsWith('#include "pch.h"\n#include "PeopleFacts.h"\n') && unit.includes('namespace DovahHub::PeopleFacts\n{'), 'a unit of its own');
  for (const name of names) {
    assert(new RegExp('\\b' + name + '\\(').test(header), name + ' is declared');
    assert(new RegExp('^    (?:bool|const char\\*|std::string) ' + name + '\\(', 'm').test(unit), name + ' is defined in PeopleFacts.cpp');
    assert(inc.includes('using DovahHub::PeopleFacts::' + name + ';'), name + ' keeps its name in main.cpp');
  }
  assert(!/\{/.test(inc), 'hub/People.inc has no code of its own left');
  assert(/condition\.data\.functionData\.function = RE::FUNCTION_DATA::FunctionID::kGetTalkedToPC;/.test(unit) &&
         unit.includes('if (current->HasKeywordByEditorID("LocTypeHold")) {'), 'the bodies moved as they were');
}

// Slice 2: the page's folders (hub/Portraits.inc -> PageFolders.cpp) and the inventory rules (hub/InventoryRules.inc ->
// InventoryRules.cpp), the same way.
for (const [inc, unit, names, body] of [
  ['Portraits.inc', 'PageFolders', ['GetDovahHubModuleDirectory', 'GetServedWebDirectory', 'CheckServedWebDirectory', 'ShowServedFolderWarning', 'GetWritableWebDirectory', 'GetPortraitDirectory'],
   'reinterpret_cast<LPCWSTR>(&GetDovahHubModuleDirectory),'],
  ['InventoryRules.inc', 'InventoryRules', ['ItemKind', 'ItemInstances', 'IsBodyArmor', 'ClassifyItem', 'IsEquippable', 'InspectInstances', 'FindRealInventoryEntry', 'g_leftHandSlot', 'g_rightHandSlot', 'AllowedItemActions'],
   'RE::BGSEquipSlot* g_leftHandSlot = nullptr;'],
]) {
  const header = read('src/' + unit + '.h'), code = read('src/' + unit + '.cpp'), left = read('src/hub/' + inc);
  assert(main.includes('#include "' + unit + '.h"'), 'main.cpp includes ' + unit + '.h');
  assert(code.startsWith('#include "pch.h"\n#include "' + unit + '.h"\n') && code.includes('namespace DovahHub::' + unit + '\n{'), unit + ' is a unit of its own');
  for (const name of names) {
    assert(new RegExp('\\b' + name + '\\b').test(header), unit + '.h declares ' + name);
    assert(left.includes('using DovahHub::' + unit + '::' + name + ';'), name + ' keeps its name in main.cpp');
  }
  assert(!/\{/.test(left), 'hub/' + inc + ' has no code of its own left');
  assert(code.includes(body), unit + ': the bodies moved as they were');
}

// Page slice: the Journey log, Stats and Skills tabs, each a factory index.html calls where the section was.
const page = read('web/index.html');
for (const [file, factory, needs, gives] of [
  ['journey.js', 'DovahHubPageJourney', 'icon, P, N, emptyState', 'renderJourney'],
  ['stats.js', 'DovahHubPageStats', 'P, N', 'renderStats'],
  ['skills.js', 'DovahHubPageSkills', 'P, N, emptyState, activeRoute', 'skillList, renderSkillList, stepSkill'],
]) {
  const script = read('web/' + file);
  assert(page.includes('<script src="' + file + '"></script>\n  <script>\n    // Interface text by its English wording') || page.indexOf('<script src="' + file + '"></script>') < page.indexOf('const P = DovahHubI18n.phrase'), file + ' loads before the page script');
  assert(page.includes('    const { ' + gives + ' } = window.' + factory + '({ ' + needs + ' });'), 'index.html calls ' + factory + ' where the section was');
  assert(script.includes('window.' + factory + ' = function (page) {') && script.includes('    return { ' + gives + ' };\n};'), file + ' gives back what the page uses');
  assert(read('scripts/package.ps1').includes("'..\\web\\" + file + "'"), file + ' is packaged');
}

console.log('PASS split: each moved slice is a unit or page script of its own, its names unchanged');
