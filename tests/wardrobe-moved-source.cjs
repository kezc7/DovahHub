// DHUB-209: the Wardrobe books one of the player's pieces as moved only once it reached the follower, and Restore keeps
// the entries whose return didn't land. tests/wardrobe-rules.cpp covers Landed, BookIfLanded and GiveBackMoved.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const calls = read('src/hub/WardrobeCalls.inc'), wardrobe = read('src/hub/Wardrobe.inc');

const move = calls.slice(calls.indexOf('// DHUB-209: booked only once it is with them'), calls.indexOf('++moved;'));
assert(move.indexOf('const auto before = WardrobeCountOf(actor, copy.object);') < move.indexOf('player->RemoveItem(copy.object, 1'), 'counted before the move');
assert(move.includes('DovahHub::WardrobeRules::Landed(before, WardrobeCountOf(actor, copy.object)) && WardrobeFindMoved(actor, piece)'), 'landed: one more with them, and it is that piece');
assert(move.includes('DovahHub::WardrobeRules::BookIfLanded(books, piece, landed)') && !move.includes('AddMoved('), 'booked only through BookIfLanded');

const restore = calls.slice(calls.indexOf('void OnWebWardrobeRestore('), calls.indexOf('WardrobePeopleNearby()'));
assert(restore.includes('DovahHub::WardrobeRules::GiveBackMoved(books->second,') && restore.includes('return GiveBack::Failed;'), 'Restore goes through GiveBackMoved');
assert(restore.includes('if (books->second.empty()) g_wardrobe.moved.erase(books);'), 'the books go only when nothing is left on them');
assert(wardrobe.includes('std::int32_t WardrobeCountOf(RE::Actor* a_actor, RE::TESBoundObject* a_object)'), 'the count helper');
console.log('PASS wardrobe moved: a move booked once it landed; Restore keeps returns that did not');
