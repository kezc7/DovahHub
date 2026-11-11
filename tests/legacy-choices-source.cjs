// DHUB-38: older shared choices merge into a save that already has some (the save's own win), and
// DovahHub's own pages never ask through window.confirm, which the game's web view doesn't show.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const page = fs.readFileSync('web/index.html', 'utf8');
const modules = fs.readFileSync('web/modules.js', 'utf8');
const homes = fs.readFileSync('web/homes.js', 'utf8');
const importer = main.slice(main.indexOf('    void OnWebImportLegacyChoices('), main.indexOf('    std::string ArmorTypeName('));
assert(!importer.includes('Import requires an empty wardrobe'), 'no refusal once a choice exists');
assert(importer.includes('DovahHub::CharacterChoices::MergeLegacy(SaveChoices(), {'));
assert(importer.includes('older choices merged into this save: {} outfit(s), {} person(s), {} custom rank(s) added'));
assert(modules.includes('window.dovahhubConfirm = function (options) { return confirmBox(options); };'));
// window.confirm only as the fallback where DovahHub's box isn't there.
for (const [name, text] of [['index.html', page], ['homes.js', homes]]) {
  for (const call of text.match(/[^.\w]confirm\(/g) || []) assert.fail(name + ' calls confirm( directly');
  assert(/window\.dovahhubConfirm\s*\?\s*window\.dovahhubConfirm\(/.test(text), name + ' asks through DovahHub');
}
assert(page.includes('id="import-legacy-result"') && page.includes("DovahHubI18n.setText(document.getElementById('import-legacy-result'), N(String(message)))"));
console.log('PASS DHUB-38: older choices merge into the save (save wins); confirmations use DovahHub\'s own box');
