// DHUB-233: what the release read of the merged features fixed, held in source.
// - A save made while an old feature DLL is still installed keeps no copy of that feature's records here: the old DLL
//   keeps its own chunk, and a copy here would be read first later and hide what it recorded meanwhile (as Keepsakes).
// - Each built-in feature starts inside its own boundary, so one that throws leaves the others starting.
// - Detached worker threads catch what they throw (Heraldry's textures, Keepsakes' portrait orders).
// - DovahHub's open key and the party card's key can never be the same key, from the page, from native or from the INI.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const read = f => fs.readFileSync(f, 'utf8').replace(/\r\n/g, '\n');
const host = read('src/FeatureHost.cpp'), settings = read('src/hub/Settings.inc'), page = read('web/index.html');

const save = host.slice(host.indexOf('void Save(SKSE::SerializationInterface* a_intfc)'), host.indexOf('bool Load(SKSE::SerializationInterface* a_intfc'));
assert(/if \(!running\.oldDamageDll\) dovah::fights::SaveRecord\(a_intfc\);/.test(save), 'no fight history saved here while DovahDamage.dll is installed');
assert(/if \(!running\.oldHeraldryDll\) dovah::Herald::OnSave\(a_intfc\);/.test(save), 'no arms saved here while DovahHeraldry.dll is installed');
assert(/Running\(\)\.oldHeraldryDll \? CosaveFile::Result\{\} : CosaveFile::ReadFile\(path, kOldHeraldryId\)/.test(host), 'nor its old chunk read then');

const start = host.slice(host.indexOf('void OnDataLoaded()'), host.indexOf('void StartHeraldry()'));
for (const what of ['Mod menus', 'Heraldry', 'Keepsakes', 'Damage']) {
  assert(start.includes('DovahHub::Boundary::Run("starting ' + what + '"'), what + ' starts inside its own boundary');
}

const textures = read('src/features/heraldry/Textures.cpp');
assert(/try \{\s*Draw\(key, job\);\s*\} catch \(const std::exception& e\) \{[^]*?Failed\(key, job\.name\);\s*\} catch \(\.\.\.\) \{[^]*?Failed\(key, job\.name\);/.test(textures),
  'Heraldry\'s texture thread marks a drawing that throws as failed');
const frames = read('src/features/keepsakes/Frames.cpp');
const order = frames.slice(frames.indexOf('std::thread([path, key, name = it->name, generation] {'), frames.indexOf('gamethread::Run("portrait ordered"'));
assert(/try \{[^]*DecodePicture[^]*\} catch \(const std::exception& e\) \{[^]*\} catch \(\.\.\.\) \{/.test(order), 'Keepsakes\' portrait order thread catches what reading the picture throws');

assert(/IsAllowedOpenScanCode\(static_cast<std::uint32_t>\(\*key\)\) &&\s*static_cast<int>\(\*key\) != g_settings\.companionHudLook\.key;/.test(settings),
  'native refuses an open key that is the party card\'s key');
assert(/cardKey != 0 && \(!IsAllowedOpenScanCode\(static_cast<std::uint32_t>\(cardKey\)\) \|\| static_cast<std::uint32_t>\(cardKey\) == loaded\.openScanCode\)\) \{[^]*?loaded\.companionHudLook\.key = 0;/.test(settings),
  'an INI party card key that clashes or isn\'t allowed is dropped at load');
assert(/if \(json\["changes"\]\.contains\("Key"\) && next\.key != 0/.test(settings), 'the party card\'s key is checked only when a change sets it');
assert(/OPEN_KEYS\.filter\(function \(k\) \{ return k\.code === s\.openKey \|\| !partyCardKey \|\| k\.code !== partyCardKey; \}\)/.test(page),
  'the page\'s open key list leaves out the party card\'s key');

console.log('PASS release read: old DLLs keep their own records, each feature starts on its own, detached threads catch, the two keys never clash');
