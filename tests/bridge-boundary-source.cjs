// DHUB-191: numbers reach the page and integers safely, and every callback another party makes into DovahHub runs behind
// Boundary, so a throw is logged instead of ending the game.
const assert = require('node:assert');
const fs = require('node:fs');
const read = file => fs.readFileSync(file, 'utf8');

const museum = read('src/hub/Museum.inc') + read('src/Museum.cpp');  // DHUB-195: the Museum moved; the Inventory rows stayed
// DHUB-195: FormatRecordValue moved into SafeNumber.h, beside the Text it calls.
assert(/inline std::string FormatRecordValue\(float value\)\s*\{\s*return Text\(value\);/.test(read('src/SafeNumber.h')) &&
       museum.includes('using DovahHub::SafeNumber::FormatRecordValue;'), 'record values are never nan or inf');
assert(museum.includes('SafeNumber::ToInt<std::uint32_t>(ExtractJsonNumberField(a_payload, "send")') &&
       museum.includes('SafeNumber::ToInt<std::size_t>(ExtractJsonNumberField(a_payload, "page")'), 'the museum page numbers are clamped');

const common = read('src/hub/Common.inc');
// DHUB-195: the JSON text helpers moved to JsonText.cpp.
assert(/result\.ec != std::errc\{\} \|\| !std::isfinite\(value\)/.test(read('src/JsonText.cpp')), 'a number field of nan or inf is "not provided"');
assert(/bool EmitToPage\(std::string_view a_function, std::initializer_list<nlohmann::json> a_args\)[\s\S]{0,300}PageBridge::Call\(/.test(common), 'EmitToPage builds its script with PageBridge');

assert(/EmitToPage\("dovahhubItem3DPose"/.test(read('src/hub/ItemPreview.inc')), 'the item pose goes through EmitToPage');
assert(!/std::format\(\s*"window\.dovahhubItem3DPose/.test(read('src/hub/ItemPreview.inc')), 'no hand-built pose script');

const mcm = read('src/Mcm.cpp');  // DHUB-195
assert(!mcm.includes('static_cast<std::int32_t>(value)'), 'MCM values reach an integer only clamped');
assert(/Boundary::Run\("an MCM page's reply", \[this\]\(\) \{ done\(\); \}\)/.test(mcm), 'a Papyrus reply runs behind Boundary');
assert(read('src/hub/Trading.inc').includes('SafeNumber::ToInt<std::int32_t>(std::floor(price + 0.5))'), 'a barter price is clamped');

const main = read('src/main.cpp');
for (const where of ['the co-save save', 'the co-save load', 'the co-save revert']) {
  assert(main.includes(`DovahHub::Boundary::Run("${where}"`), `${where} runs behind Boundary`);
}
assert(!/SetSaveCallback\(OnCosaveSave\)|SetLoadCallback\(OnCosaveLoad\)|SetRevertCallback\(OnCosaveRevert\)/.test(main), 'no co-save callback is registered bare');
assert(/RegisterListener\("SKSE", \[\][\s\S]{0,200}Boundary::Run\("an SKSE message"/.test(main), 'SKSE messages run behind Boundary');
assert(main.includes('Boundary::Run("a DovahHeraldry message"'), 'DovahHeraldry messages run behind Boundary');
assert(/DovahGameThread::Install\("DovahHub", true\);\s*\/\/[^\n]*\n\s*DovahHub::Boundary::SetLog\(/.test(main), 'the log hook is set at plugin load');

const gifts = read('src/hub/Gifts.inc');
assert(/Boundary::Value\("the hub's input handler", RE::BSEventNotifyControl::kContinue,\s*\[&\]\(\) \{ return HandleInput\(a_eventList\); \}\)/.test(gifts), 'the input sink runs behind Boundary');

const host = read('src/ModuleHost.cpp');
assert(host.includes('Boundary::Run("opening DovahHub from DovahMenu"') && host.includes('Boundary::Run("opening a DovahHub tab from DovahMenu"'), 'DovahMenu entries run behind Boundary');
assert(host.includes('Timer::LogName("a page-only module\'s test push")'), 'the test push runs on the timer, which catches a throw (DHUB-193)');

const loadouts = read('src/hub/Loadouts.inc');
assert(loadouts.includes('Boundary::Run("a loadout from DovahWheel"') && loadouts.includes('Boundary::Value("DovahWheel\'s loadout check", false'), 'DovahWheel calls run behind Boundary');
assert(/desc\.onMessage = \[\]\(const CHRONICLE_API::Message\* a_message, void\* a_user\) \{\s*DovahHub::Boundary::Run\("a Chronicle line"/.test(read('src/Talk.cpp')), 'Chronicle lines run behind Boundary');

console.log('PASS bridge and boundary: record numbers never nan, page numbers and casts clamped, every outside callback caught and logged');
