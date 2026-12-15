// DHUB-255, DHUB-256: text kept in the save or sent to a sibling is cut on a whole UTF-8 character (src/Utf8Cut.h,
// DHUB-245), never with a byte cut. A character cut in two is saved as U+FFFD (three bytes), which can take a field
// past its limit: Your Story then refused its whole record on the next load. The cuts themselves are tested natively
// (tests/biography.cpp, tests/ledger-state.cpp, tests/loadout-state.cpp).
const fs = require('node:fs');
const assert = require('node:assert/strict');
const read = (file) => fs.readFileSync(file, 'utf8');

// Your Story: a life fact's text, and a story saved with a split character loads.
const story = read('src/BiographyState.cpp');
const notice = story.slice(story.indexOf('Store::Notice('), story.indexOf('Store::Encode('));
assert(notice.length > 0 && !notice.includes('.substr(0,'), 'a life fact is not cut by bytes');
assert(notice.includes('e.subject=Cut(fact.subject,192)') && notice.includes('e.location=Cut(fact.place,192)'));
const decode = story.slice(story.indexOf('Store::Decode('), story.indexOf('Store::Clear('));
assert(decode.indexOf('CutLong(e);') > 0 && decode.indexOf('CutLong(e);') < decode.indexOf('!Valid(e)'), 'an over-long field is cut before it is checked');

// The Ledger: every text it keeps, on change and on load.
const ledger = read('src/LedgerState.cpp');
assert(!/\.substr\(0, *\d+\)/.test(ledger) && !ledger.includes('.resize(a_max)'), 'no byte cut in the Ledger');
assert(ledger.includes('DovahHub::Utf8::CutTo(text, a_max);'));

// Notes on a person, place or quest, and a wheel's name sent to DovahWheel.
const notes = read('src/hub/Notes.inc');
assert(notes.includes('DovahHub::Utf8::CutTo(note, kMaxNoteBytes);') && !notes.includes('note.resize('));
const wheels = read('src/hub/Wheels.inc');
assert(wheels.includes('DovahHub::Utf8::CutTo(text, 48);') && !wheels.includes('.substr(0, 48)'));

console.log('PASS UTF-8 cuts: Your Story, the Ledger, notes and wheel names are cut on a whole character');
