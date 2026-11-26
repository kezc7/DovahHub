// DHUB-67: Your Story's events go out to other mods as kMsgStoryEvent (game thread, after the story kept
// them), with the fields agreed with Minipets (DMP-10): kind, category, source, subject, and tier and title
// for milestone tiers. Every kMsgOutfitChanged says why someone was dressed, and the player's names the
// outfit. The table is unchanged; the version constant tells a module the messages exist.
const fs = require('node:fs'), assert = require('node:assert/strict');
const api = fs.readFileSync('src/api/DovahHub_API.h', 'utf8'), bio = fs.readFileSync('src/Biography.cpp', 'utf8');
const main = require('./lib/source.cjs').readSource('src/main.cpp'), outfits = fs.readFileSync('src/PlayerOutfits.cpp', 'utf8');
assert(api.includes('inline constexpr std::uint32_t kMsgStoryEvent = 0x44484205;'), 'the next free DHB message');
assert(api.includes('kHostWithStoryMessages = 9604;') && /inline bool HasStoryMessages\(const DovahHubApi1\* api\)\s*\{\s*return api && api->hostVersionNumber >= kHostWithStoryMessages;/.test(api));
assert(/Result \(\*SetSettingStatus\)[\s\S]*?const char\* \(\*GetLanguage\)\(\);\s*\n\s*\/\/ ---- appended in 0\.97\.0/.test(api), 'no messages in the table: GetLanguage is still followed only by the 0.97.0 reads');
// Story events.
assert(bio.includes('const auto kind=module ? ModuleKindOf(e) : e.kind;') && bio.includes('{"kind",kind}'), 'a module event carries its own kind');
assert(bio.includes('{"source",module ? ModuleIdOf(e) : std::string("dovahhub")}') && bio.includes('{"category",categoryName}'));
assert(/if \(!module && e\.kind=="milestone" && milestone\.starts_with\("milestone:"\)\)[\s\S]{0,500}out\["tier"\]=tier; out\["title"\]=NativeText::Phrase\(title\)\+" "\+kNumerals\[tier-1\];/.test(bio), 'tier and its name in the hub language');
assert(/message=StoryMessage\(store\.events\.back\(\),store\.options\.perspective\)/.test(bio), 'built from the event the story kept');
assert(bio.includes('if (!message.empty()) ModuleHost::Dispatch(DOVAHHUB_API::kMsgStoryEvent,message);'), 'sent outside the story lock; Dispatch takes it to the game thread');
// Outfits: why, and the player's own outfit.
// DHUB-116: still the four names DovahHub_API.h gives; Castle goes as town, Cold and a fight as everyday.
assert(main.includes('{ "situation", kNames[WardrobeLegacySituation(a_situation)] }, { "reason", a_reason } };'), 'reason on the Wardrobe message');
assert(main.includes('{ "reason", a_reason }, { "playerOutfit", worn.id }, { "name", worn.name },') && main.includes('{ "how", worn.automatic ? "automatic" : "manual" }'), 'and on the player\'s, with the outfit');
assert(main.includes('QueueWardrobeReapply(actor, NextWardrobeStagger(), "attach");') && main.includes('QueueWardrobeReapply(actor, std::chrono::milliseconds(500) + NextWardrobeStagger(), "load");'), 'cell attach and load say so');
assert(main.includes('WardrobeApplyAssigned(actor, false, "situation");') && main.includes('WardrobeApplyAssigned(actor.get(), true, "api");'), 'situation ticks and other mods say so');
assert(!main.includes('DispatchOutfitChanged("player"'), 'the player goes through its own message');
assert(main.includes('DispatchPlayerOutfitChanged(PlayerSituationOf(player), "situation");') && main.includes('PlayerOutfitEquipResultFrom(a_ok, a_message, "api");') && main.includes('PlayerOutfitEquipResultFrom(ok,message,"wardrobe");'), 'the player\'s three paths');
assert(/if\(ok\)\{\s*const std::lock_guard lock\{mutex\};\s*if\(op->epoch!=epoch\.load\(\)\) return;\s*lastWorn=\{op->preset,op->presetName,op->kind==OperationKind::Automatic\};/.test(outfits));
assert(outfits.includes('op->preset=preset.id;op->presetName=preset.name;') && outfits.includes('op->preset=id;op->presetName=name;'), 'manual and automatic changes say what they put on');
console.log('PASS story messages: kMsgStoryEvent with source, category, tier and title; reason on every outfit message; table unchanged');
