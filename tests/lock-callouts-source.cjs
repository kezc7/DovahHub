// DHUB-276: Your Story's HUD notice, and the bestiary's word to the Atlas and the journey log, are made after their
// own locks, so neither store holds its lock while the game or another store runs. Never Skyrim proof.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const bio = read('src/Biography.cpp');
const record = bio.slice(bio.indexOf('void Record(Event event, unsigned category, bool photo)'), bio.indexOf('void Queue(unsigned category'));
const locked = record.slice(record.indexOf('const std::lock_guard lock{mutex};'), record.indexOf('// DHUB-276'));
assert(!locked.includes('ShowHUDMessage') && locked.includes('notify=store.options.notifications;'), 'the notice is not shown under the story lock');
assert(/if \(notify\) RE::SendHUDMessage::ShowHUDMessage/.test(record.slice(record.indexOf('// DHUB-276'))), 'it is shown after');
const bestiary = read('src/hub/Bestiary.inc');
const lockAt = bestiary.indexOf('const std::lock_guard lock{ g_bestiaryMutex };\n            auto it = std::find_if');
const end = bestiary.indexOf('\n        }\n        AtlasImpl::NoteKill(victim);', lockAt);
assert(lockAt > 0 && end > lockAt, 'the kill is counted in a block of its own');
const inside = bestiary.slice(lockAt, end);
assert(!inside.includes('NoteKill') && !inside.includes('AddJourneyEntry'), 'no Atlas or journey call under the bestiary lock');
assert(bestiary.slice(end, end + 200).includes('if (!dragon.empty()) AddJourneyEntry("dragon", dragon, "", "");'), 'the dragon goes in the journey log after');
console.log('PASS lock call-outs: the story notice and the bestiary calls come after their locks');
