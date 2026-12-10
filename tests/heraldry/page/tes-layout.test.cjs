// DHR-52, DST-48: 0.4.16 crashed because CommonLib laid TES out for SE in an AE-only build, so TES::worldSpace was read
// at 0x140 instead of 0x148. Since DST-48 the shared CommonLib copy defines SKYRIM_SUPPORT_AE for AE-only builds. These
// checks keep it so: the plugin holds worldSpace at 0x148 at compile time, the build refuses a CommonLib copy without
// the AE layouts, and the copy beside this repository (when there is one) defines it.
//   node --test tests/page/tes-layout.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const ROOT = path.resolve(__dirname, '../..');
const PLUGIN = path.join(ROOT, 'src/plugin');
const code = (name) => fs.readFileSync(path.join(PLUGIN, name), 'utf8').replace(/\/\/[^\n]*/g, '');
const COMMONLIB = process.env.DOVAH_HERALDRY_COMMONLIB_PATH || path.resolve(ROOT, '../DovahStable/lib/commonlibsse-ng');

test('the plugin holds TES::worldSpace at 0x148, AE\'s place, at compile time', () => {
  const worn = code('Worn.cpp');
  assert.ok(/static_assert\(offsetof\(RE::TES, worldSpace\) == 0x148/.test(worn), 'worldSpace at 0x148');
  assert.ok(/static_assert\(offsetof\(RE::TES, gridCells\) == 0x78 && offsetof\(RE::TES, interiorCell\) == 0xC0\)/.test(worn), 'the cells the sweep walks');
});

test('the build refuses a CommonLib copy without the AE layouts', () => {
  const xmake = fs.readFileSync(path.join(ROOT, 'xmake.lua'), 'utf8');
  const onLoad = xmake.slice(xmake.indexOf("target('DovahHeraldry')"));
  assert.ok(/find\('SKYRIM_SUPPORT_AE', 1, true\)/.test(onLoad) && /raise\('DovahHeraldry: '/.test(onLoad), 'the configure check');
  // the copy beside this repository defines it for AE-only builds, and its TES.h holds worldSpace at 0x148
  const lib = path.join(COMMONLIB, 'xmake.lua');
  if (!fs.existsSync(lib)) return;
  assert.ok(fs.readFileSync(lib, 'utf8').includes('SKYRIM_SUPPORT_AE'), `${COMMONLIB} lacks the AE layouts (DST-48)`);
  assert.ok(/offsetof\(TES, worldSpace\) == 0x148/.test(fs.readFileSync(path.join(COMMONLIB, 'include/RE/T/TES.h'), 'utf8')), 'its TES.h checks 0x148');
});

test('the shield sweep walks the interior cell or the attached grid cells, and the self-test runs it', () => {
  const worn = code('Worn.cpp');
  assert.ok(/tes->interiorCell/.test(worn) && /tes->gridCells/.test(worn) && /IsAttached\(\)/.test(worn), 'the interior cell, else the attached grid cells');
  assert.ok(/SweepCount SweepShields\(\)/.test(worn), 'the self-test reaches the same sweep');
  assert.ok(/Worn::SweepShields\(\)/.test(code('SelfTest.cpp')), 'the drop step runs the sweep');
});
