// DHUB-49 fix A: the game's carrier model, its parent and the item fit's model are held (NiPointer), never
// raw, and the carrier is checked against Inventory3DManager's shown model before the preview touches it.
const fs = require('node:fs'), assert = require('node:assert/strict');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const state = main.slice(main.indexOf('struct PersonState'), main.indexOf('PersonState g_person;'));
assert(state.includes('RE::NiPointer<RE::NiNode> parent;') && state.includes('RE::NiPointer<RE::NiAVObject> carrier;'), 'carrier and parent held');
assert(!/RE::NiNode\* parent = nullptr;|RE::NiAVObject\* carrier = nullptr;/.test(state), 'no raw carrier pointers');
const fit = main.slice(main.indexOf('struct ItemFit'), main.indexOf('ItemFit g_itemFit;'));
assert(fit.includes('RE::NiPointer<RE::NiAVObject> model;'), 'item fit model held');
assert(/bool PersonCarrierCurrent\(\)[\s\S]{0,400}models\.back\(\)\.spModel\.get\(\) == g_person\.carrier\.get\(\);/.test(main), 'current means the model the game shows');
const update = main.slice(main.indexOf('void UpdatePerson(RE::Inventory3DManager& a_manager)'), main.indexOf('g_person.carrier->SetAppCulled(true);'));
assert(/if \(g_person\.attached && !PersonCarrierCurrent\(\)\) \{[\s\S]{0,200}DetachChild[\s\S]{0,400}g_person\.attached = false;\s*g_person\.carrier\.reset\(\);\s*g_person\.parent\.reset\(\);\s*return;/.test(update), 'a swapped carrier is left before any use, re-attached next frame');
assert(update.indexOf('!PersonCarrierCurrent()') < update.indexOf('g_person.parent->AttachChild'), 'checked before attaching or updating');
const remove = main.slice(main.indexOf('void RemovePerson(bool a_reloadItem)'), main.indexOf('g_person = PersonState{};'));
assert(remove.includes('if (g_person.carrier && PersonCarrierCurrent() && !othersShown) {'), 'only a carrier still shown is un-culled, and only once no other slot shows someone (DHUB-229)');
assert(main.includes('the game changed the preview\'s carrier model; attaching to the new one'), 'the log line');
console.log('PASS person carrier: held carrier, parent and fit model; checked every frame before use');
