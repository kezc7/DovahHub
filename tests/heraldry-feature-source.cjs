// DHUB-215 (merge cut 3): Heraldry built into DovahHub. Its switch, its API answering nothing while it's off, its
// records in DovahHub's co-save with an older save's DHER chunk read once, its settings file copied once, the forge's
// global, and DovahHeraldry.esp: the same name and form IDs as DovahHeraldry 0.5.0, with the global and its five
// recipes' conditions on it. MERGE-DESIGN.md section 9 row 3.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { execFileSync } = require('node:child_process');
const read = f => fs.readFileSync(f, 'utf8').replace(/\r\n/g, '\n');
const features = read('src/Features.h');
const host = read('src/FeatureHost.cpp');
const feature = read('src/features/heraldry/Feature.cpp');
const api = read('src/api/DovahHeraldry_API.h');
const lifecycle = read('src/hub/Lifecycle.inc');
const pack = read('scripts/package.ps1');
const release = read('scripts/release.ps1');
const esp = read('scripts/esp.ps1');

// The switch: on for a new install, its own key, and off while the old DLL is loaded.
assert.match(features, /bool heraldry = true;/, 'Heraldry is on by default');
assert(features.includes('"Heraldry"'), 'its key in DovahHub.ini');
assert.match(features, /oldHeraldryDll/, 'the old DLL is a reason it stays off');
assert(host.includes('::GetModuleHandleW(L"DovahHeraldry.dll")'), 'the old DLL is looked for by name');
assert(host.includes('DovahHeraldry is now part of DovahHub. Untick the old DovahHeraldry mod in your mod manager, and keep DovahHeraldry.esp ticked.'),
  'the old DLL\'s box says what to do');

// The API: exported from DovahHub.dll, nothing while the feature is off, and the header finds it there.
assert.match(feature, /extern "C" __declspec\(dllexport\) const void\* DovahHeraldry_RequestApi\(std::uint32_t a_version\)\n\{\n    if \(dovah::Herald::Feature::Decided\(\) && !dovah::Herald::Feature::On\(\)\) return nullptr;/,
  'DovahHeraldry_RequestApi answers nothing while Heraldry is off');
assert(!read('src/features/heraldry/Api.cpp').includes('dllexport'), 'Api.cpp no longer exports it itself');
assert.match(api, /L"DovahHeraldry\.dll", L"DovahHub\.dll"/, 'the header looks in the old DLL, then DovahHub.dll');

// Started only when on, once, at kDataLoaded; the load hooks only after a load that worked.
assert.match(host, /void StartHeraldry\(\)/, 'StartHeraldry at kDataLoaded');
assert.match(feature, /void OnPostLoadGame\(bool a_loaded\)/, 'the post-load hook knows whether the load worked');
assert(lifecycle.includes('OnPostLoadGame(g_saveReady.load())'), 'the lifecycle passes whether the save loaded');

// The co-save: Heraldry's records in WYFR, saved on or off; an older save's DHER chunk read before the load and taken
// only when WYFR had none of Heraldry's records.
assert(host.includes("kOldHeraldryId = 'DHER'"), 'DovahHeraldry\'s chunk id');
assert(host.includes('CosaveFile::ReadFile(path, kOldHeraldryId)'), 'the DHER chunk is read from the .skse file');
assert.match(host, /dovah::Herald::OnSave\(a_intfc\);  \/\/ DHUB-215: on or off/, 'Heraldry\'s records are saved whether it runs or not');
assert.match(host, /if \(dovah::Herald::OwnsRecord\(a_type\)\) \{\n\s+dovah::Herald::LoadRecord\(a_intfc, a_type, a_version, a_length\);[\s\S]{0,80}g_sawHeraldryRecord = true;/,
  'a WYFR record of Heraldry\'s is loaded and noted');
assert.match(host, /if \(sawHeraldry\) \{[\s\S]{0,200}left unread[\s\S]{0,80}\} else \{\n\s+for \(const auto& chunk : pending\.heraldry\)/,
  'DHER is taken only when the save had none of Heraldry\'s records under DovahHub');
assert.match(host, /dovah::Herald::Revert\(dovah::Herald::Feature::Started\(\)\)/, 'revert touches the world only while Heraldry runs');

// Its settings: DovahHub-Heraldry.ini, copied once from DovahHeraldry.ini, which is left as it was.
assert(host.includes('"DovahHub-Heraldry.ini"') && host.includes('"DovahHeraldry.ini"'), 'the two settings files');
assert.match(host, /if \(!std::filesystem::exists\(g_heraldryIni, heraldryError\) && std::filesystem::is_regular_file\(oldHeraldryIni, heraldryError\)\)/,
  'copied only while DovahHub-Heraldry.ini doesn\'t exist');

// The forge: DovahHeraldry_Enabled (0x813) set from the switch, or kept at 1 while the old DLL draws the arms.
assert(feature.includes('kForgeGlobal = 0x813;') && feature.includes('LookupForm<RE::TESGlobal>(kForgeGlobal, "DovahHeraldry.esp")'), 'the global by form ID in DovahHeraldry.esp');
assert(host.includes('SetForgeGlobal(running.heraldry || running.oldHeraldryDll)'), 'the global follows Heraldry, or the old DLL');

// DovahHeraldry.esp: built and round-tripped with DovahHub.esp, packaged under its own name.
assert.match(esp, /\$Plugins\s*= @\('DovahHub', ?'DovahHeraldry'(, ?'DovahHubKeepsakes')?\)/, 'esp.ps1 builds both plugins (and, DHUB-217, Keepsakes\')');
assert(pack.includes("'..\\build\\esp\\DovahHeraldry.esp'") && pack.includes("(Join-Path $outputRoot 'DovahHeraldry.esp')"), 'package.ps1 ships DovahHeraldry.esp at the top');
const espDir = 'esp/DovahHeraldry';
const yamls = [];
const walk = d => fs.readdirSync(d, { withFileTypes: true }).forEach(e => e.isDirectory() ? walk(path.join(d, e.name)) : e.name.endsWith('.yaml') && yamls.push(path.join(d, e.name)));
walk(espDir);
const keys = yamls.map(f => (read(f).match(/^FormKey: ([0-9A-F]{6}):DovahHeraldry\.esp$/m) || [])[1]).filter(Boolean).sort();
// Every form ID DovahHeraldry 0.5.0 had (the copy at dd6ba50), unchanged, and the one new global.
const before = execFileSync('git', ['ls-tree', '-r', '--name-only', 'dd6ba50', '--', espDir], { encoding: 'utf8' }).split('\n')
  .filter(f => f.endsWith('.yaml'))
  .map(f => (execFileSync('git', ['show', 'dd6ba50:' + f], { encoding: 'utf8' }).replace(/\r\n/g, '\n').match(/^FormKey: ([0-9A-F]{6}):DovahHeraldry\.esp$/m) || [])[1])
  .filter(Boolean).sort();
assert(before.length >= 18, 'DovahHeraldry 0.5.0\'s records were read (' + before.length + ')');
assert.deepEqual(keys.filter(k => k !== '000813'), before, 'every form ID of DovahHeraldry 0.5.0 is kept, and no other is added');
assert(keys.includes('000813'), 'the global DovahHeraldry_Enabled is 0x813');
const global = read(path.join(espDir, 'Globals', 'DovahHeraldry_Enabled - 000813_DovahHeraldry.esp.yaml'));
assert.match(global, /^MutagenObjectType: GlobalShort\nFormKey: 000813:DovahHeraldry\.esp\nEditorID: DovahHeraldry_Enabled\nData: 1\n/, 'a short global, 1 in the plugin');
const recipes = fs.readdirSync(path.join(espDir, 'ConstructibleObjects')).filter(f => f.endsWith('.yaml'));
assert.equal(recipes.length, 5, 'DovahHeraldry\'s five recipes');
for (const recipe of recipes) {
  const text = read(path.join(espDir, 'ConstructibleObjects', recipe));
  assert.match(text, /^- MutagenObjectType: ConditionFloat\n  Data:\n    MutagenObjectType: GetGlobalValueConditionData\n    Global: 000813:DovahHeraldry\.esp\n  ComparisonValue: 1\n(?=CreatedObject:)/m,
    recipe + ' needs DovahHeraldry_Enabled at 1, as its last condition');
}

// DHUB-216: every record DovahHeraldry.esp names is renamed into the player's language, with its English name exactly
// as the plugin has it (Translate looks the English up), and no entry hides inside a comment.
const settingsCpp = read('src/features/heraldry/HeraldSettings.cpp');
const table = settingsCpp.slice(settingsCpp.indexOf('kItemNames[] = {'), settingsCpp.indexOf('};', settingsCpp.indexOf('kItemNames[] = {')));
assert(table.length > 20, 'kItemNames is found');
const code = table.split('\n').map(line => line.replace(/\/\/.*$/, '')).join('\n');
const entries = Object.fromEntries([...code.matchAll(/\{ 0x([0-9A-F]{3}), "([^"]+)" \}/g)].map(m => [m[1].padStart(6, '0'), m[2]]));
assert(!/\/\/[^\n]*\{ 0x/.test(table), 'no item entry inside a comment');
const named = {};
for (const f of yamls) {
  const text = read(f);
  const name = text.match(/^Name:\n  TargetLanguage: English\n  Value: (.+)$/m);
  if (name) named[text.match(/^FormKey: ([0-9A-F]{6}):/m)[1]] = name[1];
}
assert.equal(Object.keys(named).length, 8, 'DovahHeraldry.esp names eight records');
assert.deepEqual(entries, named, 'kItemNames is every named record of DovahHeraldry.esp, with its English name');
const catalog = read('tools/heraldry/localization/catalog.txt');
for (const english of new Set(Object.values(named))) assert(catalog.split('\n').some(line => line.startsWith(english + '|')), english + ' is in Heraldry\'s catalogue');

// The release: Heraldry's assets made and checked, its own gates run, and only the kinds that ship are staged.
assert(release.includes("& (Join-Path $PSScriptRoot 'heraldry-assets.ps1')"), 'release.ps1 makes Heraldry\'s meshes and textures');
for (const gate of ["'build_catalog.py', '--check'", "@('coverage.py')", "tests\\heraldry\\localization", "gen-charges.cjs') --check", "node --test @heraldryPageTests"])
  assert(release.includes(gate), 'release.ps1 runs ' + gate);
assert.match(release, /\$skipped -ne 0/, 'a skipped Heraldry page test fails the release');
assert(pack.includes("@('meshes\\DovahHeraldry', '*.nif', '*.xml'), @('textures\\DovahHeraldry', '*.dds')"), 'only meshes, physics and .dds textures are staged');
assert(pack.includes('DovahHub leaves out any file over 1 MiB'), 'the Herald page is held to the module host\'s limits');
const assets = read('scripts/heraldry-assets.ps1');
assert(!/[A-Z]:\\\\(Program Files|Users|Development)/i.test(assets), 'heraldry-assets.ps1 names no folder of one machine');
for (const v of ['DOVAH_BLENDER', 'DOVAH_SKYRIM_DATA', 'DOVAH_XPMSSE_RESOURCE', 'DOVAH_XPMSSE_SKELETON', 'DOVAH_7ZIP'])
  assert(assets.includes("'" + v + "'") && read('BUILDING.md').includes('`' + v + '`'), v + ' is read and documented');
console.log('PASS heraldry feature: switch, gated API, co-save and DHER import, settings copy, forge global, DovahHeraldry.esp ' + keys.length + ' records, release gates');
