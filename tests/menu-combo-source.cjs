// DHUB-253: the list of mod menus opens on LB+X by default (it was Back+Start, which is DovahPad's Start + Back safety
// switch too). The gate and the move are tested natively (tests/menu/pad.cpp, tests/menu/combo.cpp); this pins the
// pieces around them: the new INI, the page's choices and notes, the two refusals and the README.
'use strict';
const fs = require('node:fs');
const assert = require('node:assert/strict');
const { readSource } = require('./lib/source.cjs');
const read = file => fs.readFileSync(file, 'utf8');

const settings = read('src/features/menu/Settings.cpp');
const combo = read('src/features/menu/core/ComboSetting.h');
const comment = combo.match(/kComment = "([^"]+)"/)[1];
// A new DovahHub-Menu.ini: LB+X, under the comment the move writes, and already marked as moved.
assert(settings.includes(`"${comment}\\r\\n"\r\n            "ControllerCombo=LB+X\\r\\n"`), 'the default INI says LB+X under the move\'s comment');
assert(settings.includes('"ControllerComboMoved=true\\r\\n"'), 'and is marked, so nothing moves it');
assert(!/ControllerCombo=Back\+Start\\r\\n/.test(settings), 'Back+Start is no longer the default INI\'s');
assert(read('src/features/menu/Settings.h').includes('std::string controllerCombo = "LB+X";'), 'LB+X is the default value');
// Load moves the old default once and logs it; Apply refuses LB+X while DovahHub's chord is LB + X.
assert(/Combo::MoveOffBackStart\(text, hubLbX\)/.test(settings) && /is now LB\+X/.test(settings), 'Load moves Back+Start and logs it');
assert(/Combo::Clashes\(a_value\.asString\(\), DovahHub::PadChords::g_hubLbX\.load\(\)\)[\s\S]{0,400}failure\("error\.comboClash"\)/.test(settings),
  'Apply refuses LB+X with error.comboClash');
assert(/DovahHub::PadChords::g_menuLbX = values\.controllerCombo == "LB\+X";/.test(settings), 'Load says when the list opens on LB+X');
assert(/ChronicleOpensOnLbX\(ReadChronicleSettings\(\)\)/.test(settings), 'Load reads Chronicle\'s pad opener');

// The page: LB+X first of the four choices, the note, and Chronicle's warning when it applies.
const link = read('src/features/menu/HubLink.cpp');
const values = [...link.matchAll(/combos\.emplace_back\(Json::Object\{ \{ "value", "([^"]+)" \}/g)].map(m => m[1]);
assert.deepEqual(values, ['LB+X', 'Back+Start', 'Back+Y', 'Off'], 'the page offers LB+X first: ' + values.join(', '));
assert(/values\.chronicleLbX && values\.controllerCombo == "LB\+X"[\s\S]{0,120}settings\.chronicleClash/.test(link), 'Chronicle on LB+X adds its warning to the note');

// The input hook maps LB+X to LB and X; nothing else holds LB.
const input = read('src/features/menu/Input.cpp');
assert(input.includes('const auto first = combo == "LB+X" ? Core::Pad::kLB : Core::Pad::kBack;'), 'LB+X holds LB');
assert(input.includes('combo == "LB+X" ? Core::Pad::kX :'), 'and presses X');
assert(input.includes('g_pad.Begin(eligible, first, second, firstDown, firstOnPad);'), 'the gate is told both buttons (and, DHUB-254, XInput\'s LB)');

// DovahHub's own side: it says when its chord is LB + X, and refuses LB + X while the list has it.
const hub = readSource('src/main.cpp');
assert(/DovahHub::PadChords::g_hubLbX = g_openComboArmed && IsLbX\(/.test(hub), 'DovahHub says when it opens on LB + X');
assert(/controllerEnabled && IsLbX\(\*modifier, \*button\) && DovahHub::PadChords::g_menuLbX\.load\(\)[\s\S]{0,400}RefreshSettings\(g_view, "menuClash"\)/.test(hub),
  'its save refuses LB + X while the list has it');
const page = read('web/index.html');
const clash = page.match(/menuClash: \[P\('([^']+)'\), 'is-warning'\]/);
assert(clash, 'the page has a menuClash outcome');
const key = 's_' + require('node:crypto').createHash('sha1').update(clash[1]).digest('hex').slice(0, 12);
for (const code of ['en', 'fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko']) {
  const entries = JSON.parse(read('web/locales/' + code + '.json'));
  assert(entries[key] && (code === 'en' || entries[key] !== clash[1]), code + ' has the menuClash message');
}

// The list's catalogue: the note no longer says Hold Back, and the two new messages are in all ten languages.
for (const code of ['en', 'fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko']) {
  const entries = JSON.parse(read('web/menu/locales/' + code + '.json'));
  assert(/LB/.test(entries['settings.controllerNote']) && /X/.test(entries['settings.controllerNote']), code + ': the note names LB and X');
  for (const message of ['settings.chronicleClash', 'error.comboClash']) assert(entries[message] && /LB \+ X/.test(entries[message]), code + ' has ' + message);
}
assert(!/Hold Back/.test(JSON.parse(read('web/menu/locales/en.json'))['settings.controllerNote']), 'the English note no longer says Hold Back');

// The README: the new combo, the move, the refusals, Chronicle and DovahPad.
const readme = read('README.md');
assert(!/Back and Start on a\s+controller\)/.test(readme) && /opened with Home \(or LB and X on a\s+controller\)/.test(readme), 'the README names LB and X');
assert(/moves a DovahHub-Menu\.ini that still says Back\+Start to LB\+X, once/.test(readme), 'the README says Back+Start moves once');
assert(/Chronicle can open on LB and X too/.test(readme) && /DovahPad sits in front of DovahHub/.test(readme), 'the README names Chronicle and DovahPad');
console.log('PASS menu combo: LB+X by default, moved once from Back+Start, refused beside DovahHub\'s own LB + X, in ten languages');
