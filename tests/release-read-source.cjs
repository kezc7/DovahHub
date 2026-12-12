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

// Replies redraw the page immediately, including a fresh snapshot under the same mutex.
const loadouts = read('src/hub/Loadouts.inc'), outfits = read('src/PlayerOutfits.cpp');
assert.equal((loadouts.match(/const std::lock_guard lock\{ mutex \};\s+if \(const auto\* \w+ = Find\(state, id\)\) loadout = \*\w+;\s+\}\s+(?:\/\/[^\n]*\s+)?if \((?:id && )?!loadout\.id\) \{\s+Reply\(false,/g) || []).length, 2,
  'missing edit and equip targets reply after unlocking');
assert(/if\(!missing\) state\.automatic=next;\s*\}\s*(?:\/\/[^\n]*\s*)?if\(missing\)\{notify\(false,/.test(outfits),
  'an invalid automatic slot cannot notify while taking the snapshot lock');

const after = host.slice(host.indexOf('void OnPostLoadGame(bool'), host.indexOf('void Save(SKSE::'));
assert(/if \(!a_loaded\) \{[^]*?g_pending = \{\};[^]*?OnPostLoadGame\(false\);\s+return;\s+\}/.test(after.split('TakePending(')[0]),
  'a failed load clears pending history before import and skips ready callbacks');
for (const what of ['Mod menus', 'Heraldry', 'Keepsakes', 'Damage']) {
  assert(host.includes('Boundary::Run("preparing ' + what + ' settings"'), what + ' settings have their own exception boundary');
}
for (const [name, last] of [['menu', 'Input::Init();'], ['heraldry', 'SelfTest::Install();'], ['keepsakes', 'selftest::Install();']]) {
  const source = read('src/features/' + name + '/Feature.cpp');
  assert(source.includes('g_attempted.exchange(true)') && source.indexOf(last) > 0 && source.indexOf('g_started = true;') > source.indexOf(last));
  assert(start.includes('g_running.' + name + ' = ') && start.includes('g_running.damage = dovah::feature::Started();'));
}
assert(/Hub::Init\(\);\s+if \(!Hub::Available\(\)\) return;/.test(read('src/features/menu/Feature.cpp')));
assert(read('src/ModuleHost.cpp').slice(read('src/ModuleHost.cpp').indexOf('void OnKeyOwner(')).includes('const auto* menu = DOVAHMENU_API::RequestApi();'));

const payment = frames.slice(frames.indexOf('gamethread::Run("portrait ordered"'), frames.indexOf('player->RemoveItem(gold, frames::kPortraitCost'));
assert(/frames::CannotCommission\([^]*?g_table\.Portraits\(\)\.size\(\), ok,[^]*?!refusal\.empty\(\)[^]*?return;/.test(payment),
  'a portrait has to qualify again immediately before it is paid for');
assert(settings.includes('LoadoutsImpl::UsesBareKey(next.key)') && read('src/hub/Gifts.inc').includes('if (LoadoutsImpl::UsesBareKey(key)) return false;'));
assert.equal((loadouts.match(/BareKey\((?:loadout\.)?key\) && [^\n]*g_settings\.companionHudLook\.key/g) || []).length, 2,
  'both a loadout and its cycle binding check the party card key');
const hud = read('src/hub/CompanionHud.inc');
assert(hud.indexOf('Model::PreventsIdle(row)') > 0 && hud.indexOf('Model::PreventsIdle(row)') < hud.indexOf('Model::Fold('));
assert(hud.slice(hud.indexOf('void OnLoad()'), hud.indexOf('joinOrder.Clear();')).includes('calmSince.reset()'));

console.log('PASS release read: startup, save ownership, stale replies, portrait payment, party keys and idle fade');
