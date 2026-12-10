// DHR-68: the Thane's canton row, as the page builds it from a real state. The layer table is built outside the page's
// own state, so anything it reads must be in scope there; the row is opened here with the holds the game couldn't
// read, as a state reply gives them. Runs without the relay.
//   node --test tests/page/thane-row.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const PAGE = path.join(path.resolve(__dirname, '../..'), 'Data/PrismaUI/views/DovahHub/modules/heraldry');

function loadPage() {
  const sandbox = { setTimeout: () => 0 };
  sandbox.globalThis = sandbox;
  vm.createContext(sandbox);
  vm.runInContext(fs.readFileSync(path.join(PAGE, 'locales.js'), 'utf8'), sandbox);
  vm.runInContext(fs.readFileSync(path.join(PAGE, 'herald.js'), 'utf8'), sandbox);
  return sandbox.DovahHeraldryPage;
}

const PLAIN = { v: 1, shape: 'heater', field: { division: 'plain', tinctures: ['azure'] } };
// Array.from builds the list in this context: the page's own arrays come from its sandbox
const holdsOf = (options) => Array.from(options, ([, arms]) => arms && arms.thane).filter(Boolean);

test('the Thane row lists every hold when the game read them all', () => {
  const page = loadPage();
  const row = page.LAYERS.find((l) => l.id === 'thane');
  const options = row.options(PLAIN);
  assert.equal(options.length, 12);  // None, the nine holds, the two dragon cantons
  assert.deepEqual(holdsOf(options), ['haafingar', 'reach', 'whiterun', 'eastmarch', 'rift', 'pale', 'falkreath', 'hjaalmarch', 'winterhold']);
});

test('a hold the game could not read is left out, unless the arms bear its canton', () => {
  const page = loadPage();
  const row = page.LAYERS.find((l) => l.id === 'thane');
  page.setThaneUnread(['reach', 'pale']);
  const options = row.options(PLAIN);
  assert.equal(options.length, 10);
  assert.ok(!holdsOf(options).includes('reach') && !holdsOf(options).includes('pale'));
  const bearing = row.options({ ...PLAIN, thane: 'reach' });
  assert.ok(holdsOf(bearing).includes('reach') && !holdsOf(bearing).includes('pale'));
  page.setThaneUnread(null);
  assert.equal(row.options(PLAIN).length, 12);
});

test('a greyed hold says which Thane to become, in the chosen language', () => {
  const page = loadPage();
  assert.equal(page.earnHint('thane-whiterun'), 'Become Thane of Whiterun first.');
  assert.equal(page.earnHint('thane-reach'), 'Become Thane of The Reach first.');
  page.setLanguage('de');
  const german = page.earnHint('thane-whiterun');
  assert.ok(german.startsWith('Werde zuerst Thane von ') && !german.includes('{0}'), german);
  assert.equal(page.earnHint('nothing-such'), '');
});
