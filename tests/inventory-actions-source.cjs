// DHUB-266: Equip with no unworn copy says it's already equipped (ammo asked the game to equip a count of 0), and a
// drop over several tempered or enchanted stacks finds each next stack again after the drop before it, so no list read
// before a drop is used after it. Never Skyrim proof.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const actions = read('src/hub/Actions.inc');
const equip = actions.slice(actions.indexOf('if (action == "equip" || action == "equipLeft") {'), actions.indexOf('if (action == "unequip") {'));
assert(/if \(!instance \|\| unwornCount <= 0\) \{[^\n]*\n\s*return \{ false, Ui\("\{0\} is already equipped\.", name\) \};/.test(equip), 'no unworn copy, no equip');
const drop = actions.slice(actions.indexOf('if (action == "drop") {'), actions.indexOf('if (action == "favorite" || action == "unfavorite") {'));
assert(!drop.includes('for (const auto& [xList, stackCount] : inst.unworn)'), 'the stacks read before the first drop are not walked after it');
assert(/for \(int stacks = 0; remaining > 0 && stacks < 64; \+\+stacks\) \{\s*auto now = player->GetInventory\(\);[\s\S]{0,300}const auto fresh = InspectInstances\(\*at->second\.second, at->second\.first\);[\s\S]{0,400}player->DropObject\(object, xList, take\);/.test(drop),
  'each stack is found again before it is dropped');
console.log('PASS inventory actions: no equip of 0, each stack found again before it is dropped');
// DHUB-279: the charge's "Still busy" reply is sent from the game thread, not the page's listener thread.
{
  const busy = actions.slice(actions.indexOf('if (g_chargeBusy.exchange(true)) {'), actions.indexOf('DovahHub::GameThread::Defer([charge]()'));
  assert(/DovahHub::GameThread::Defer\(\[text\]\(\) \{\s*SendChargeResult\(\{ \{ "formId", text \}, \{ "ok", false \}, \{ "message", "Still busy with the last one\." \} \}\);\s*\}\);/.test(busy), 'busy reply on the pump');
  console.log('PASS inventory actions: the charge busy reply goes through the pump');
}
