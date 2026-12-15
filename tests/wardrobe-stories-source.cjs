// DHUB-116 to DHUB-120: the Wardrobe's rules (src/WardrobeRules.h, driven in tests/wardrobe-rules.cpp) wired into the
// game. This pins the wiring: where situations come from, the usual in a fight, Random, empty slots and better copies
// after each dressing, who may be dressed, the player's moved pieces, the trade sink, and the self-test's steps.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const main = read('src/main.cpp'), checks = read('src/SelfTestChecks.cpp');
const rules = read('src/WardrobeRules.h');

// DHUB-116: six slots saved by name; Castle by editor ID; Cold from the cell, the sky and the region; the player's
// outfits and the API keep four situations.
assert(main.includes('std::map<std::string, DovahHub::WardrobeRules::Slots> situations;'));
assert(main.includes('std::string_view(editorId) == "LocTypeCastle"'), 'Castle is found by editor ID');
assert(main.includes('place.outdoors = cell && cell->IsExteriorCell();') && main.includes('WeatherDataFlag::kRainy, RE::TESWeather::WeatherDataFlag::kSnow') &&
       main.includes('place.snowyRegion = WardrobeSnowyRegion(cell);'), 'Cold: outdoors, in rain or snow or a snowy region');
assert(main.includes('return DovahHub::WardrobeRules::SituationOf(place);'));
assert(rules.includes('// Sleep > Castle > Home > Town > Cold > Adventuring.'));
assert(main.includes('DovahHub::PlayerOutfits::Tick(bedMenu ? static_cast<int>(kWardrobeSleep) : PlayerSituationOf(player)'), "the player's outfits keep four");
// A fight: the usual, in the poll and on every dressing; the poll no longer skips fights.
const poll = main.slice(main.indexOf('    void WardrobePollSituations()'), main.indexOf('    // The player\'s automatic outfits'));
assert(poll.includes('const bool fighting = actor->IsInCombat();') && !poll.includes('actor->IsInCombat() || g_wardrobePreviewing'), 'the poll dresses for a fight');
assert(main.includes('const int id = WardrobeResolve(FormKey(a_actor), fighting ? kWardrobeAdventuring : situation, fighting, a_actor->GetFormID(), a_reroll);'));
// Random: picks per actor, rolled again when the situation changes, not in a fight; the reroll avoids the worn one.
assert(main.includes('if (!a_inCombat && rolls->situation != a_situation) {'), 'a new situation rolls again');
assert(main.includes('pick = DovahHub::WardrobeRules::Roll(pool, a_reroll && deciding ? worn : 0, WardrobeRandom());'));
assert(main.includes('{ "dovahhubWardrobeRandom", OnWebWardrobeRandom },') && main.includes('{ "dovahhubWardrobeReroll", OnWebWardrobeReroll },'));

// DHUB-117 and DHUB-118: after every dressing in an outfit, better copies go on, then empty slots follow the setting.
assert(/if \(ok\) \{\s*WardrobeAfterDress\(a_actor, \*outfit\);/.test(main), 'after each dressing');
assert(/void WardrobeAfterDress\(RE::Actor\* a_actor, const WardrobeOutfit& a_outfit\)\s*\{\s*WardrobeWearBetterCopies\(a_actor, a_outfit\);\s*WardrobeClearEmptySlots\(a_actor, a_outfit\);/.test(main));
assert(main.includes('if (!DovahHub::WardrobeRules::KeepExtra(g_wardrobe.emptySlots, WardrobeSlotsOf(armor), covered)) off.emplace_back(armor, extra);'));
assert(main.includes('if (!copy.worn || copy.outfitItem) continue;'), 'only gear the outfit didn\'t make');
assert(main.includes('if (!DovahHub::WardrobeRules::IsBetterCopy(made, candidate)) continue;'));
// A trade or gift with someone dressed: re-dressed when it closes.
assert(main.includes('WardrobeRegisterTradeSink();') && main.includes('QueueWardrobeReapply(actor, std::chrono::milliseconds(300), "trade");'));

// DHUB-119: every change goes through WardrobeTarget, which asks who they are; saving what they wear is allowed at Save only.
assert(main.includes('const auto verdict = WardrobeAccessOf(actor);') &&
       main.includes('(verdict.access == DovahHub::WardrobeRules::Access::SaveOnly && !a_saveOnly)'), 'Off and Save only refuse changes, with the reason');
assert(main.includes('auto* actor = WardrobeTarget(refId, &why, true);'), 'Save what they wear works at Save only');
assert(main.includes('person.child = a_actor->IsChild();') && main.includes('DovahHub::JsonRead::Value(member, "role", std::string()) == "spouse"'));

// DHUB-120: moved pieces are booked, never outfit items; a re-dress makes only what no moved piece covers.
assert(main.includes('const auto plan = DovahHub::WardrobeRules::PlanMoved(a_keys, books->second,'));
assert(main.includes('const bool ok = WardrobeDressInItems(a_actor, plan.make, a_now, a_missing);'));
assert(main.includes('player->RemoveItem(copy.object, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, copy.extra, actor);'), 'moved with their extra data');
assert(main.includes('if (copy.quest || copy.outfitItem) continue;'), 'quest items are never listed');
assert(main.includes('actor->RemoveItem(copy->object, 1, RE::ITEM_REMOVE_REASON::kStoreInContainer, copy->extra, player);'), 'given back');
assert(main.includes('root["moved"][person] = list;') && main.includes('const auto it = root.find("moved")'), 'the books are saved with the game');

// The page: native's reply to dovahhubWardrobeMovable has its own name, since native's calls are window functions too.
const page = read('web/index.html');
assert(main.includes('"window.dovahhubWardrobeMovableList && window.dovahhubWardrobeMovableList("') && page.includes('window.dovahhubWardrobeMovableList = function (reply) {') &&
       !page.includes('window.dovahhubWardrobeMovable = '), 'the pieces reply never overwrites the native call');
assert(page.includes("{ key: 'castle', label: P('Castle'), index: 4, name: 'castle' }") && page.includes("{ key: 'cold', label: P('Cold'), index: 5, name: 'cold' }"), "the page's slot indexes match native's");
// The self-test: after the 0.99.0 turn, the Wardrobe's stages, then done.
assert(checks.includes('Wardrobe(a_turn, 0);') && checks.includes('WaitFor(a_turn, 1500, []() { return false; }, [a_turn, a_stage](bool) { Wardrobe(a_turn, a_stage + 1); });'));
for (const step of ['"wardrobe.situations"', '"wardrobe.emptyslots"', '"wardrobe.move"']) assert(main.includes(step), step);
assert(main.includes('logger::info("DovahHub: self-test: {} put back as they were{}", t.person,'));
// DHUB-263: a stage that stops early (the follower or the armour gone) puts everything back too, and stage 2 reads the
// follower's book from a copy taken before the re-dress, which can erase their books.
{
  const st = main.slice(main.indexOf('std::string WardrobeSelfTestJson(int a_stage)'));
  assert(/if \(!actor \|\| !player \|\| !armor \|\| !gauntlets \|\| !helmet\) \{[\s\S]{0,250}if \(t\.outfit\) rollback\(\);\s*return reply\(false\);/.test(st), 'an early stop rolls back');
  assert(/\/\/ Stage 3: put everything back\.\s*rollback\(\);\s*return reply\(false\);/.test(st), 'stage 3 rolls back');
  const two = st.slice(st.indexOf('if (a_stage == 2) {'), st.indexOf('// Stage 3'));
  assert(two.includes('std::optional<Moved> book;') && !two.includes('books->second.front())') && two.indexOf('= books->second.front();') < two.indexOf('WardrobeApplyAssigned('), 'the book is copied before the re-dress');
}
assert(!/AddTask|AddUITask/.test(read('src/hub/WardrobeCalls.inc')), 'game work through the pump only');
console.log('PASS wardrobe stories wired: situations and Cold, the usual in a fight, Random, empty slots and better copies after each dressing, who may be dressed, moved pieces, the trade sink, and the self-test');
