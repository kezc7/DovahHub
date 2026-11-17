// DHUB-135 (TEAM-RULES, 17 Nov): every setting saved from a page is logged once per save with its old and new value.
// Every handler that writes a DovahHub.ini setting (a page call that assigns g_settings.* and saves) logs it through
// SettingsLog::Line (src/SettingsLog.h, held by tests/settings-log.cpp), taking the old value before it changes; none
// keeps the older "set to <new>" line beside it.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const handlers = [];
for (const name of fs.readdirSync('src/hub').filter(n => n.endsWith('.inc'))) {
  const text = fs.readFileSync(path.join('src/hub', name), 'utf8').replace(/\r\n/g, '\n');
  const starts = [...text.matchAll(/\n    void (OnWeb[A-Za-z0-9]+)\(const char\*[^)]*\)\n    \{/g)];
  starts.forEach(m => {
    // The function's own body: up to the brace that closes it.
    let depth = 0, end = text.indexOf('{', m.index);
    for (let i = end; i < text.length; i++) {
      if (text[i] === '{') depth++;
      else if (text[i] === '}' && --depth === 0) { end = i + 1; break; }
    }
    const body = text.slice(m.index, end);
    if (/g_settings\.[A-Za-z]+ = /.test(body) && /SaveSettings\(\)/.test(body)) handlers.push({ file: name, name: m[1], body });
  });
}
assert(handlers.length >= 19, 'the settings handlers are found (' + handlers.length + ')');
for (const { file, name, body } of handlers) {
  assert(/DovahHub::SettingsLog::Line\(/.test(body), file + ' ' + name + ' logs through SettingsLog::Line');
  assert(!/logger::info\("DovahHub: [^"]* set to \{\}/.test(body), file + ' ' + name + ' has no second "set to" line');
  const assigned = [...body.matchAll(/g_settings\.([A-Za-z]+) = /g)].map(m => m[1]).filter(f => !['webCode', 'webKey', 'webDevices', 'takeoverStations', 'openModifier', 'openButton', 'openScanCode', 'controllerEnabled'].includes(f));
  for (const field of assigned) {
    assert(new RegExp('(before|Before)\\w* = g_settings\\.' + field + '\\b|const auto previous = g_settings;').test(body), file + ' ' + name + ': the old ' + field + ' is kept before it changes');
  }
}
// The web access code is a secret: its line says a new one was made, never the code.
const settings = fs.readFileSync('src/hub/Settings.inc', 'utf8');
assert(settings.includes('setting Web access code: a new code was made') && !/Line\("Web access code"/.test(settings), 'the access code is never logged');
assert(fs.readFileSync('src/main.cpp', 'utf8').includes('#include "SettingsLog.h"'));
console.log('PASS settings log source: ' + handlers.length + ' settings handlers each log once through SettingsLog::Line with the old value kept first; the access code is never logged');
