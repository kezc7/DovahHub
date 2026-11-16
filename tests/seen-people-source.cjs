const fs = require('node:fs');
const assert = require('node:assert/strict');
const page = fs.readFileSync('web/index.html', 'utf8');
const native = require('./lib/source.cjs').readSource('src/main.cpp');
// Unique NPCs close by, in front of the player and in line of sight are noted a few times a second, and kept in the co-save.
assert(native.includes('void SeenPeopleTick()') && native.includes('player->HasLineOfSight(actor, unused)'));
assert(native.includes("kSeenRecord = 'SEEN'") && native.includes('SaveSeenPeople(a_intfc);') && native.includes('LoadSeenPeople(a_intfc, version);'));
assert(native.includes('g_seenPeople.clear();'));
// They're listed, marked Seen until talked to, and never let into Relationships by rank alone.
// DHUB-125: a quest's target is let in too (people-roles-source.cjs).
assert(native.includes('if (!talked && !following && encounters == 0 && !seen && !inQuest)'));
assert(native.includes('row.seen = seen && !talked && !following;') && native.includes('flag("seen", row.seen);'));
assert(page.includes('seen: p.seen === true,') && page.includes('data-filter="seen"'));
assert(page.includes('DovahHubI18n.setText(tag, DovahHubI18n.message("s_56564dcb2a15"))') && page.includes("(activePeopleFilter !== 'seen' || person.seen)"));
console.log('PASS seen people: noted nearby, kept in the co-save, listed with a Seen tag and chip');
