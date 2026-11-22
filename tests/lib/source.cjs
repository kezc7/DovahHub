// DHUB-80: main.cpp includes its sections from src/hub/*.inc, in order, as one translation unit. readSource reads a
// file with those sections put back where they're included, so a test reads main.cpp as the compiler does and a pin
// finds its code whichever file the section is in. Other files are read as they are.
'use strict';
const fs = require('node:fs');
const path = require('node:path');

function readSource(file) {
  const text = fs.readFileSync(file, 'utf8');
  return text.replace(/^#include "(hub\/[A-Za-z0-9_-]+\.inc)"\r?\n/gm, (line, inc) => readSource(path.join(path.dirname(file), inc)));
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

module.exports = { readSource, savePhase };
