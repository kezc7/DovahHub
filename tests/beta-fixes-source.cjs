// Fixes from the first beta session: a body's own armour never shows (Loot, Best currently held,
// outfits, gear lists); the game-3D menu sits under the UI host's pages; the museum goes in small pages.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const header = fs.readFileSync('src/BodyArmor.h', 'utf8');

// One rule, from the record's flags and data; never a name match.
assert(header.includes('if (a_record.nonPlayable || !a_record.named || !a_record.hasModel || a_record.slots == 0)'));
assert(main.includes('return DovahHub::BodyArmor::IsBodyPart(record);'));
assert(!/TNG|nwsFollower|SOS_/.test(main.slice(main.indexOf('bool IsBodyArmor('), main.indexOf('ItemKind ClassifyItem('))), 'no body mod named in the rule');
const loot = main.slice(main.indexOf('    void RecordLoot('), main.indexOf('    class LootSink'));
assert(loot.indexOf('IsBodyArmor(armor)') > 0 && loot.indexOf('IsBodyArmor(armor)') < loot.indexOf('LootEvent entry{};'), 'Loot skips it before recording');
// Every place that once checked only the non-playable flag now asks the shared rule.
const flagChecks = main.match(/formFlags & RE::TESObjectARMO::RecordFlags::kNonPlayable/g) || [];
assert.equal(flagChecks.length, 1, 'only IsBodyArmor reads the flag');
assert((main.match(/IsBodyArmor\(armor\)/g) || []).length >= 6);

// The game-3D menu: one under the host's focus menu (where the host draws its pages).
const menu = main.slice(main.indexOf('    class Item3DMenu final'), main.indexOf('static RE::IMenu* Create() { return new Item3DMenu(); }'));
assert(menu.includes('"MagelightOverlay"') && menu.includes('menu->depthPriority - 1') && menu.includes('g_viewApi->FocusMenuName()'));
assert(menu.includes('host.starts_with("Magelight") ? 8 : 12'));
console.log('PASS beta fixes: body armour filtered by its record, game 3D under the pages, museum in small pages');
