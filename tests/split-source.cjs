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

console.log('PASS split: each moved slice is a unit of its own, its names unchanged in main.cpp');
