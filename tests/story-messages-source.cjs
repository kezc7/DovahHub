// DHUB-67: Your Story's events go out to other mods as kMsgStoryEvent (game thread, after the story kept
// them), and the player's kMsgOutfitChanged names which of the player's outfits went on. The table is
// unchanged; the version constant tells a module the messages exist.
const fs = require('node:fs'), assert = require('node:assert/strict');
const api = fs.readFileSync('src/api/DovahHub_API.h', 'utf8'), bio = fs.readFileSync('src/Biography.cpp', 'utf8');
const main = fs.readFileSync('src/main.cpp', 'utf8'), outfits = fs.readFileSync('src/PlayerOutfits.cpp', 'utf8');
assert(api.includes('inline constexpr std::uint32_t kMsgStoryEvent = 0x44484205;'), 'the next free DHB message');
assert(api.includes('kHostWithStoryMessages = 9603;') && /inline bool HasStoryMessages\(const DovahHubApi1\* api\)\s*\{\s*return api && api->hostVersionNumber >= kHostWithStoryMessages;/.test(api));
assert(/Result \(\*SetSettingStatus\)[\s\S]*?const char\* \(\*GetLanguage\)\(\);\s*\};/.test(api), 'the table still ends with GetLanguage');
// Every recorded event, the module's own kind and id for AddStoryEvent ones.
assert(bio.includes('{"kind",module ? ModuleKindOf(e) : e.kind},{"module",module ? ModuleIdOf(e) : std::string()}'));
assert(/message=StoryMessage\(store\.events\.back\(\),store\.options\.perspective\)/.test(bio), 'built from the event the story kept');
assert(/if \(!message\.empty\(\)\) SKSE::GetTaskInterface\(\)->AddTask\(\[message=std::move\(message\)\]\(\) \{ ModuleHost::Dispatch\(DOVAHHUB_API::kMsgStoryEvent,message\); \}\);/.test(bio), 'sent from a game-thread task, outside the story lock');
// The player's outfit.
assert(main.includes('{ "playerOutfit", worn.id }, { "name", worn.name }, { "how", worn.automatic ? "automatic" : "manual" }'));
assert(!main.includes('DispatchOutfitChanged("player"') && (main.match(/DispatchPlayerOutfitChanged\(WardrobeSituationOf\(player\)\)/g) || []).length === 2, 'both player paths send the full message');
assert(outfits.includes('if(ok){const std::lock_guard lock{mutex};lastWorn={op->preset,op->presetName,op->kind==OperationKind::Automatic};}'));
assert(outfits.includes('op->preset=preset.id;op->presetName=preset.name;') && outfits.includes('op->preset=id;op->presetName=name;'), 'manual and automatic changes say what they put on');
console.log('PASS story messages: kMsgStoryEvent for every recorded event, player outfit named in kMsgOutfitChanged, table unchanged');
