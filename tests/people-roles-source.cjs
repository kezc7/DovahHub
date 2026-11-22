// DHUB-125: People's roles, quest people, stock, Find Item and Track on map, held in the source: roles from Skyrim.esm's
// own factions and the class (never names), look only (nothing taken, moved or rolled early), game-thread work, the
// quest marker through DovahHub.esp and the game's own Quest functions, and the hidden markers kept in the co-save.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const read = f => fs.readFileSync(f, 'utf8').replace(/\r\n/g, '\n');
const inc = read('src/hub/PeopleRoles.inc'), rules = read('src/PeopleRoles.h'), nearby = read('src/hub/PeopleNearby.inc');
const main = read('src/main.cpp'), cosave = read('src/hub/CoSave.inc'), settings = read('src/hub/Settings.inc');
const pack = read('scripts/package.ps1'), release = read('scripts/release.ps1');
const quest = read('esp/DovahHub/Quests/DovahHubTrack - 000800_DovahHub.esp.yaml'), record = read('esp/DovahHub/RecordData.yaml');

// Roles: Skyrim.esm's records by form ID, and the class for what a trainer teaches. No names.
assert(/kJobTrainerFaction = 0xE3A49/.test(rules) && /kJobInnkeeperFaction = 0x5091B/.test(rules) && /kJobFenceFaction = 0x806AA/.test(rules) &&
  /kPotentialMarriageFaction = 0x19809/.test(rules) && /kCurrentFollowerFaction = 0x5C84E/.test(rules), 'the role factions, checked against Skyrim.esm');
assert(/LookupForm<RE::TESFaction>\(a_id, "Skyrim\.esm"\)/.test(inc), 'looked up in Skyrim.esm');
assert(/faction->IsVendor\(\) && faction != set\.currentFollower/.test(inc), 'a merchant trades through a vendor faction, never the follower\'s own trade');
assert(/vendorValues\.buysStolen\) a_roles\.fence = true/.test(inc), 'a merchant who buys stolen goods is a fence too');
assert(/npcClass->data\.maximumTrainingLevel > 0[\s\S]{0,300}data\.teaches\.get\(\)/.test(inc) && /GetActorValueInfo/.test(inc), 'a trainer\'s skill and level from their class, named by the game');
assert(!/GetName\(\)[^;]*(trainer|innkeeper|fence|merchant)/i.test(inc), 'never judged by a name');

// Quest people: the targets of the journal's shown objectives, listed even if not met.
assert(/objective->state\.get\(\) != RE::QUEST_OBJECTIVE_STATE::kDisplayed/.test(inc) && /GetAliasedRef\(target->alias\)/.test(inc), 'shown objectives\' targets');
assert(/const bool inQuest = quested != questTargets\.end\(\);\s*if \(!talked && !following && encounters == 0 && !seen && !inQuest\)/.test(nearby), 'a quest lets them on the list');
assert(/row\.unmet = inQuest && !talked && !following && !seen && encounters == 0;/.test(nearby), 'and marks them Not met');

// Look only: inventories read without being filled, nothing taken, moved or bought.
assert(/GetInventory\(\[\]\(RE::TESBoundObject& a_object\) \{ return a_object\.GetFormType\(\) != RE::FormType::LeveledItem; \}, true\)/.test(inc),
  'reading never rolls a merchant\'s stock early, and a leveled list is never an item (DHUB-129)');
// DHUB-129: only named items; no price rather than -1.
assert(/if \(!name \|\| !DovahHub::PeopleRoles::ShowsAsItem\(name, missingName\)\) continue;/.test(inc), 'no "<Missing Name>" or nameless entry');
assert(/item\.value >= 0 \? nlohmann::json\(item\.value\) : nlohmann::json\(nullptr\)/.test(inc), 'a price the game can\'t give is sent as none');
// DHUB-130: Companions and People's Following tag: DFC's party, or the follower faction and the teammate flag together.
const facegen = read('src/hub/FaceGen.inc');
assert(/const bool following = InPlayerParty\(actor\);/.test(facegen) && /row\.following = InPlayerParty\(actor\);/.test(nearby), 'both use the party rule');
assert(/DFC_API::RequestApi4\(\); v4 && v4->IsFollowingPlayer\) \{\s*out\.dfc\.api = 4;\s*out\.dfc\.verdict = v4->IsFollowingPlayer\(id\);/.test(inc), 'DFC\'s own verdict first (API 4)');
assert(/out\.dfc\.inParty = v1->IsInParty\(id\);\s*out\.dfc\.notImported = !out\.dfc\.inParty && DfcNotImported\(v1\)\.contains\(id\);/.test(inc) && /DovahHub::JsonRead::Value\(member, "imported", true\)\) continue;/.test(inc),
  'an older DFC: its party and the followers it lists but doesn\'t hold');
assert(/GetFactionRank\(set\.currentFollower, false\)/.test(inc) && !/GetFollowerKind/.test(inc), 'without DFC the follower faction; never GetFollowerKind for this');
// DHUB-138: InPlayerParty is CheckFollowing's verdict, and each Companions snapshot logs one line per person who could
// be a companion (loaded near the player and following, a teammate, in the follower faction or on DFC's roster), then
// the rest of DFC's roster, not loaded and so not listed.
assert(/bool InPlayerParty\(RE::Actor\* a_actor\)\s*\{\s*return a_actor && CheckFollowing\(a_actor\)\.following;/.test(inc), 'InPlayerParty is CheckFollowing\'s verdict');
assert(/if \(check\.following \|\| check\.teammate \|\| check\.rank >= 0 \|\| roster\.contains\(actor->GetFormID\(\)\)\) \{\s*LogFollowCheck\(actor, true, check\);/.test(inc), 'one line per loaded person who could be a companion');
assert(/for \(const auto id : roster\) \{\s*if \(logged\.contains\(id\)\) continue;[\s\S]{0,400}LogFollowCheck\(actor, false, CheckFollowing\(actor\)\);/.test(inc), 'and one for each roster member not loaded');
assert(/\}\);\s*\}\s*\/\/ DHUB-138: who could be a companion, and why each is listed or not\.\s*LogCompanionVerdicts\(\);/.test(facegen), 'at each Companions snapshot, after the party is read');
assert(/IsFollowingPlayer\)\(std::uint32_t formID\);/.test(read('src/api/DFC_API.h')), 'DFC_API.h is version 4\'s (DFC 250bc0a)');
assert(!/RemoveItem|AddObjectToContainer|AddItem|PickUpObject|Activate\(|DropObject|Barter|PlayerCharacter::GetSingleton\(\)->Add/.test(inc), 'nothing is taken, moved or bought');
assert(/if \(!object \|\| count <= 0 \|\| object->GetFormType\(\) == RE::FormType::LeveledItem\) continue;[\s\S]{0,200}object->IsGold\(\)[\s\S]{0,200}entry->IsQuestObject\(\)\) continue;/.test(inc), 'gold apart, quest items left out');
assert(/a_object->GetFormType\(\) == RE::FormType::Ingredient\) return out;/.test(inc), 'ingredients show no effects');
assert(/if \(!g_peopleInventories\.load\(\)\) \{\s*reply\["error"\] = "off";/.test(inc), 'a person\'s own inventory only with the setting on');
assert(/const bool inventories = a_inventories && g_peopleInventories\.load\(\);/.test(inc), 'Find Item searches inventories only with it on');
for (const fn of ['OnWebGetPersonGoods', 'OnWebFindItem', 'OnWebTrackPerson']) {
  const at = inc.indexOf('void ' + fn + '(');
  assert(at > 0 && /DovahHub::GameThread::Defer\(/.test(inc.slice(at, at + 1400)), fn + ' does its game work on the game thread');
}

// Track on map: DovahHub.esp's quest, the game's own Quest functions, every hidden quest remembered and shown again.
assert(/kPlugin = "DovahHub\.esp"/.test(rules) && /kTrackQuest = 0x800/.test(rules) && /kTrackObjective = 10/.test(rules));
assert(/FormKey: 000800:DovahHub\.esp/.test(quest) && /Type: Misc/.test(quest) && /- Index: 10/.test(quest) && /Name: Tracked/.test(quest) && /- Optional/.test(quest), 'the plugin\'s quest, alias and objective');
assert(/Flags:\s*- Small/.test(record) && /Version: 1\.7/.test(record), 'ESL-flagged, a 1.70 header');
assert(/variable\.Pack\(a_quest\);/.test(inc) && /CallQuestFunction\(other, "SetActive", false\)/.test(inc) && /CallQuestFunction\(other, "SetActive", true\)/.test(inc),
  'other quests\' markers hidden and shown with the game\'s own SetActive');
assert(/CallQuestFunction\(quest, "SetObjectiveDisplayed", static_cast<std::int32_t>\(kTrackObjective\), true, true\)/.test(inc), 'the objective shown');
assert(/quest->ForceRefIntoAlias\(kTrackAlias, a_actor\);\s*if \(quest->GetAliasedRef\(kTrackAlias\)\.get\(\)\.get\(\) != a_actor\) return "alias";/.test(inc), 'the alias holds them, checked');
assert(!/MoveTo|SetPosition|Teleport/.test(inc), 'no teleport');
assert(/SaveTrack\(a_intfc\);/.test(cosave) && /type == kTrackRecord\) \{\s*LoadTrack\(a_intfc, version\);/.test(cosave) && /RevertTrack\(\);/.test(require('./lib/source.cjs').savePhase('Revert')), 'the hidden quests kept in the co-save');
assert(/ResolveFormID\(id, resolved\)\) g_track\.hidden\.push_back\(resolved\)/.test(inc), 'and resolved again after a load order change');

// Wiring: the page's calls, the setting, the package.
for (const name of ['dovahhubGetPersonGoods', 'dovahhubFindItem', 'dovahhubTrackPerson', 'dovahhubSetPeopleInventories']) assert(main.includes('{ "' + name + '", '), name + ' registered');
assert(/key == "ShowInventories"/.test(settings) && /"ShowInventories=" << \(g_settings\.peopleInventories/.test(settings), '[People] ShowInventories in DovahHub.ini');
assert(/Copy-Item -LiteralPath \$esp -Destination \(Join-Path \$outputRoot 'DovahHub\.esp'\)/.test(pack) && /'people-goods\.js', 'people-goods\.css'/.test(pack), 'packaged');
assert(/& \(Join-Path \$PSScriptRoot 'esp\.ps1'\) check/.test(release), 'the release builds the plugin and checks it round-trips');
console.log('PASS people roles source: roles from Skyrim.esm\'s factions and the class, quest people met or not, look only, game thread, Track on map through DovahHub.esp with markers restored, packaged');
