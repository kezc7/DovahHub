// DHUB-218 (merge cut 5): Settings > Diagnostics' suite list. The old DLLs of the features now built into DovahHub
// (DovahDamage, DovahMenu) are out of kSuite; each built-in feature is one row, "Built in" or "Built in, turned off",
// with Keepsakes (no Features row, the player's decision 10) listed only while it runs. An old DLL still loaded keeps
// its own registered row. MERGE-DESIGN.md section 9 row 5 and "DovahHub itself".
const assert = require('node:assert/strict');
const fs = require('node:fs');
const read = f => fs.readFileSync(f, 'utf8').replace(/\r\n/g, '\n');
const host = read('src/ModuleHost.cpp');

const table = host.slice(host.indexOf('constexpr SuiteMod kSuite[] = {'), host.indexOf('};', host.indexOf('constexpr SuiteMod kSuite[] = {')));
assert(table.length > 0, 'kSuite is there');
for (const gone of ['DovahDamage', 'DovahMenu', 'DovahHeraldry', 'DovahHubKeepsakes']) {
  assert(!table.includes(gone), `kSuite no longer looks for ${gone}'s DLL`);
}
for (const kept of ['DovahWheel.dll', 'Chronicle.dll', 'MiniPets.dll', 'DovahStable.dll', 'DovahWorks.dll', 'DovahFollowerControl.dll']) {
  assert(table.includes(kept), `kSuite keeps ${kept}`);
}
assert(!/std::string_view\(a_mod\.name\) == "Dovah(Damage|Menu)"/.test(host), 'SuiteRow has no built-in special cases left');

const built = host.slice(host.indexOf('std::array<BuiltInFeature, 4> BuiltInFeatures()'));
assert(built.includes('{ "DovahDamage", "damage", damage, true,'), 'DovahDamage: listed, running as Damage runs');
assert(built.includes('{ "DovahMenu", "dovahmenu", DovahMenu::Feature::Started(), true,'), 'DovahMenu: listed, running as the list runs');
assert(built.includes('{ "DovahHeraldry", "heraldry", dovah::Herald::Feature::Started(), true,'), 'DovahHeraldry: listed, running as Heraldry runs');
assert(built.includes('{ "DovahHub Keepsakes", "keepsakes", keepsakesOn, keepsakesOn,'), 'Keepsakes: listed only while it runs');

const json = host.slice(host.indexOf('std::string SuiteJson()'), host.indexOf('void LogSuite()'));
assert(json.includes('{ "state", "builtin" }, { "status", feature.running ? "Built in" : "Built in, turned off" }'), 'the row says built in, and whether it runs');
assert(json.includes('a_feature.running && module.id == a_feature.moduleId'), "a built-in module is its row only while it runs here; an old DLL's stays its own");

// The two status texts are the page's, translated.
const en = JSON.parse(fs.readFileSync('web/locales/en.json', 'utf8'));
for (const text of ['Built in', 'Built in, turned off']) {
  assert(Object.values(en).includes(text), `"${text}" is a page string`);
}
console.log('suite-builtin-source: PASS');
