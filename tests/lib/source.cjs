// DHUB-80: main.cpp includes its sections from src/hub/*.inc, in order, as one translation unit. readSource reads a
// file with those sections put back where they're included, so a test reads main.cpp as the compiler does and a pin
// finds its code whichever file the section is in. Other files are read as they are.
'use strict';
const fs = require('node:fs');
const path = require('node:path');

// DHUB-195: sections that moved out of main.cpp into units of their own, and out of index.html's page script into
// scripts of their own. readSource('src/main.cpp') ends with the moved units and readPage() with the moved scripts,
// so a pin still finds its code after a move (split-source.cjs pins the moves themselves).
const MOVED_UNITS = ['src/PeopleFacts.cpp', 'src/PageFolders.cpp', 'src/InventoryRules.cpp', 'src/HubView.cpp', 'src/JsonText.cpp',
  'src/TabSwitches.cpp', 'src/Pictures.cpp', 'src/GameClock.cpp', 'src/ItemCategories.cpp', 'src/FormKeys.cpp', 'src/NowImpl.cpp',
  'src/ItemIcons.cpp', 'src/QuestText.cpp', 'src/JourneyLog.cpp', 'src/Worlds.cpp', 'src/AtlasImpl.cpp',
  'src/FreezeProbes.cpp', 'src/GameText.cpp', 'src/Mcm.cpp', 'src/LedgerImpl.cpp',
  'src/Character.cpp', 'src/Museum.cpp'];
const MOVED_PAGE = ['web/journey.js', 'web/stats.js', 'web/skills.js', 'web/loot.js', 'web/bestiary.js', 'web/quests.js',
  'web/library.js', 'web/museum.js', 'web/character.js', 'web/alchemy.js', 'web/crafting.js', 'web/mods.js'];

function readSource(file) {
  const text = fs.readFileSync(file, 'utf8');
  const joined = text.replace(/^#include "(hub\/[A-Za-z0-9_-]+\.inc)"\r?\n/gm, (line, inc) => readSource(path.join(path.dirname(file), inc)));
  if (path.normalize(file) !== path.normalize('src/main.cpp')) return joined;
  return [joined].concat(MOVED_UNITS.map(unit => fs.readFileSync(unit, 'utf8'))).join('\n');
}

// index.html with the page sections that moved into scripts of their own after it.
function readPage() {
  return [fs.readFileSync('web/index.html', 'utf8')].concat(MOVED_PAGE.map(file => fs.readFileSync(file, 'utf8'))).join('\n');
}

// DHUB-192: one phase's steps from the save lifecycle table (src/hub/Lifecycle.inc): 'PreLoad', 'Revert', 'PostLoad' or
// 'NewGame', in the order they run.
const PHASE_HEADS = {
  PreLoad: ['// Before a load (kPreLoadGame).', '// The co-save revert'],
  Revert: ['// The co-save revert', '// After a load (kPostLoadGame).'],
  PostLoad: ['// After a load (kPostLoadGame).', '// A new game (kNewGame).'],
  NewGame: ['// A new game (kNewGame).', 'logger::info("DovahHub: save lifecycle:'],
};
function savePhase(phase) {
  const text = fs.readFileSync('src/hub/Lifecycle.inc', 'utf8').replace(/\r\n/g, '\n');
  const [from, to] = PHASE_HEADS[phase];
  const a = text.indexOf(from), b = text.indexOf(to, a);
  if (a < 0 || b < 0) throw new Error('no ' + phase + ' section in src/hub/Lifecycle.inc');
  return text.slice(a, b);
}

module.exports = { readSource, readPage, savePhase, MOVED_UNITS, MOVED_PAGE };
