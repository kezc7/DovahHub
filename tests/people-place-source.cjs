// DHUB-121: People's Location picture comes from DovahHub's own map at the person's place, never a stock picture.
// The rule is src/PersonPlace.h (tests/person-place.cpp); the page is tests/people-place-browser-check.js. This pins
// the native wiring and that no stock location picture ships.
const fs = require('node:fs'), assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const main = read('src/main.cpp'), page = read('web/index.html'), checks = read('src/SelfTestChecks.cpp');

// Native: outdoors where they are; inside, a door of that interior whose other side is outdoors; else the location's
// map marker; else null. Root worldspaces, like the Map's pictures.
assert(main.includes('facts.exterior = cell && cell->IsExteriorCell() && world;'));
assert(main.includes('facts.door = PersonPlaceDoor(cell, at, placeWorld);') && main.includes('if (other && other->IsExteriorCell() && world) {'));
assert(main.includes('const auto marker = location->worldLocMarker.get();'));
assert(main.includes('FillPersonPlace(actor, row);'));
assert(main.includes('script += ",\\"place\\":";') && main.includes('script += "null";'), 'the row sends place, or null');
// Page: the place survives the People payload, the crop draws from the world's own map, and nothing stock is left.
assert(page.includes('place: p.place && typeof p.place.world === \'string\''), 'People keeps the place');
assert(page.includes('const at = placeOnMap(worldById(worldId), x, y);') && page.includes('withImageFallback(img, at.map.file'), 'the crop is the world\'s own map picture');
assert(!/art\/location-/.test(page) && !/LOCATION_ART/.test(page), 'no stock location picture is used');
for (const art of ['camp', 'city', 'dungeon', 'fortress', 'other', 'settlement', 'town']) assert(!fs.existsSync('web/art/location-' + art + '.svg'), 'location-' + art + '.svg is gone');
assert(page.includes("personShowOnMap.hidden = !person.location && !person.hold && !person.place;"), 'nowhere known: no Show on Map');
// The self-test asks the page.
assert(checks.includes('AskPage(a_turn, "place", 15000') && page.includes("ask.kind === 'place' ? selfTestPlace()"));
console.log('PASS people place wired: a crop of DovahHub\'s own map at their place (outdoors, the door out, or their location\'s marker), else no picture; no stock pictures left');
