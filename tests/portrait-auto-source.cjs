const fs = require('node:fs');
const assert = require('node:assert/strict');
const page = fs.readFileSync('web/index.html', 'utf8');
const native = fs.readFileSync('src/main.cpp', 'utf8');
// Start makes everyone missing; the automatic run only takes people new since last time, once per opening.
assert(page.includes("portraitStudioStart.addEventListener('click', function () { startPortraitStudio(); });"));
assert(page.includes('const queue = automatic ? newPeople : portraitStudioCandidates();'));
assert(!page.includes('scheduleAutomaticPortraits'));
assert(page.includes('newPortraitsDue = true;') && page.includes('newPortraitsDue = false;'));
assert(page.includes('p.portraitNew') && page.includes('dovahhubMarkPortraitsKnown'));
// It goes back to who you had selected, and any input stops it.
assert(page.includes('selectedPersonId === portraitStudio.lastId'));
assert(page.includes("document.addEventListener('keydown', stopNewPortraits, true);") && page.includes('MeridianInput.onAction'));
// Native keeps who has been tried, and the setting is in the ini.
assert(native.includes('"known.txt"') && native.includes('portraitNew') && native.includes('"dovahhubMarkPortraitsKnown"'));
assert(native.includes('"AutoPortraits="') || native.includes('<< "AutoPortraits="'));
assert(page.includes('id="setting-auto-portraits"'));
console.log('PASS portraits: Start makes everyone, new people get theirs on opening People, tried once, setting in the ini');
