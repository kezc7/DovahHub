const fs = require('node:fs');
const assert = require('node:assert/strict');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const handler = main.slice(main.indexOf('    void SKSEMessageHandler('));
const postLoad = handler.match(/case SKSE::MessagingInterface::kPostLoadGame:\s*(?:\/\/[^\n]*\n\s*)*g_saveReady = ([^;]+);/);
assert(postLoad, 'Extract the actual post-load readiness expression');
assert.equal(postLoad[1], 'message->data != nullptr && message->dataLen == sizeof(bool)',
    'SKSE sends the bool as the data value (0/1), never as a bool pointer');
assert(/case SKSE::MessagingInterface::kPreLoadGame:\s*\+\+g_obodyPresetRequest;\s*g_saveReady = false;/.test(handler));
assert(/case SKSE::MessagingInterface::kNewGame:\s*g_saveReady = true;/.test(handler));
fs.writeFileSync('build/post-load-game-production.inc',
    `bool PostLoadGameSucceeded(const Message* message) { return ${postLoad[1]}; }\n`);
console.log('PASS SKSE post-load success is a value, not a dereferenced pointer; production expression extracted, preload/new-game guards retained');
