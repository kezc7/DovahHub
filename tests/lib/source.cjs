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

module.exports = { readSource };
