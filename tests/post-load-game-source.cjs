const fs = require('node:fs');
const assert = require('node:assert/strict');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const handler = main.slice(main.indexOf('    void SKSEMessageHandler('));
const postLoad = handler.match(/case SKSE::MessagingInterface::kPostLoadGame:\s*(?:\/\/[^\n]*\n\s*)*g_saveReady = ([^;]+);/);
assert(postLoad, 'Extract the actual post-load readiness expression');
assert.equal(postLoad[1], 'message->data != nullptr && message->dataLen == sizeof(bool)',
    'SKSE sends the bool as the data value (0/1), never as a bool pointer');
// DHUB-192: the steps are in the lifecycle table: before a load the OBody requests go, then the save isn't ready; a new
// game is ready first.
const { savePhase } = require('./lib/source.cjs');
assert(/Phase::PreLoad, 10, \[\]\(\) \{ \+\+g_obodyPresetRequest; \}\);\s*add\("save", "save not ready", Phase::PreLoad, 20, \[\]\(\) \{ g_saveReady = false; \}\);/.test(savePhase('PreLoad')));
assert(/add\("save", "save ready", Phase::NewGame, 10, \[\]\(\) \{ g_saveReady = true; \}\);/.test(savePhase('NewGame')));
fs.writeFileSync('build/post-load-game-production.inc',
    `bool PostLoadGameSucceeded(const Message* message) { return ${postLoad[1]}; }\n`);
console.log('PASS SKSE post-load success is a value, not a dereferenced pointer; production expression extracted, preload/new-game guards retained');
