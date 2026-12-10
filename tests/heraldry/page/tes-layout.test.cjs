// DHR-52, DST-48: 0.4.16 crashed because CommonLib laid TES out for SE in an AE-only build, so TES::worldSpace was read
// at 0x140 instead of 0x148. Since DST-48 the shared CommonLib copy defines SKYRIM_SUPPORT_AE for AE-only builds. These
// checks keep it so: the plugin holds worldSpace at 0x148 at compile time, the build refuses a CommonLib copy without
// the AE layouts, and the copy beside this repository (when there is one) defines it. DHUB-215: inside DovahHub the
// CommonLib copy is DovahHub's own (lib/commonlibsse-ng at 8b032fa), whose skyrim_ae option gives the AE layouts, and
// the release configures AE only; the plugin's compile-time check is unchanged.
//   node --test tests/heraldry/page/tes-layout.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const ROOT = path.resolve(__dirname, '../../..');
const PLUGIN = path.join(ROOT, 'src/features/heraldry');
const code = (name) => fs.readFileSync(path.join(PLUGIN, name), 'utf8').replace(/\/\/[^\n]*/g, '');
const COMMONLIB = path.join(ROOT, 'lib/commonlibsse-ng');

test('the plugin holds TES::worldSpace at 0x148, AE\'s place, at compile time', () => {
  const worn = code('Worn.cpp');
  assert.ok(/static_assert\(offsetof\(RE::TES, worldSpace\) == 0x148/.test(worn), 'worldSpace at 0x148');
  assert.ok(/static_assert\(offsetof\(RE::TES, gridCells\) == 0x78 && offsetof\(RE::TES, interiorCell\) == 0xC0\)/.test(worn), 'the cells the sweep walks');
});

test('the release builds AE only, against a CommonLib copy with the AE layouts', () => {
  const release = fs.readFileSync(path.join(ROOT, 'scripts/release.ps1'), 'utf8');
  assert.ok(/xmake f [^\n]*--skyrim_ae=y --skyrim_se=n --skyrim_vr=n/.test(release), 'the release configures AE only');
  const lib = fs.readFileSync(path.join(COMMONLIB, 'xmake.lua'), 'utf8');
  assert.ok(/option\("skyrim_ae"[\s\S]{0,200}add_defines\("ENABLE_SKYRIM_AE=1"\)/.test(lib), 'its skyrim_ae option gives the AE layouts');
  assert.ok(fs.readFileSync(path.join(ROOT, 'xmake.lua'), 'utf8').includes("includes('lib/commonlibsse-ng')"), 'DovahHub builds against that copy');
});

test('the shield sweep walks the interior cell or the attached grid cells, and the self-test runs it', () => {
  const worn = code('Worn.cpp');
  assert.ok(/tes->interiorCell/.test(worn) && /tes->gridCells/.test(worn) && /IsAttached\(\)/.test(worn), 'the interior cell, else the attached grid cells');
  assert.ok(/SweepCount SweepShields\(\)/.test(worn), 'the self-test reaches the same sweep');
  assert.ok(/Worn::SweepShields\(\)/.test(code('SelfTest.cpp')), 'the drop step runs the sweep');
});
