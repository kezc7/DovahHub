// The Herald tab's Family view (family.js, DHR-49, DHR-23, DHR-53): what it shows for each reply to "family", and when
// it's offered at all, with DovahHub's Family page taking the family, the gallery, or both.
//   node --test tests/page/family.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const ROOT = path.resolve(__dirname, '../..');
const PAGE = path.join(ROOT, 'Data/PrismaUI/views/DovahHub/modules/heraldry');

// just enough of a DOM for family.js: elements by data-dher name, created elements that keep their children
function element() {
  return { hidden: false, innerHTML: '', textContent: '', className: '', children: [], attrs: {},
    appendChild(c) { this.children.push(c); return c; }, setAttribute(k, v) { this.attrs[k] = v; } };
}

function loadFamily() {
  const html = fs.readFileSync(path.join(PAGE, 'index.html'), 'utf8');
  const names = [...html.matchAll(/data-dher="(fam-[a-z-]+)"/g)].map((m) => m[1]);
  const els = Object.fromEntries(names.map((n) => [n, element()]));
  const sandbox = { document: { createElement: element } };
  sandbox.globalThis = sandbox;
  vm.createContext(sandbox);
  vm.runInContext(fs.readFileSync(path.join(PAGE, 'family.js'), 'utf8'), sandbox);
  const mod = { root: { querySelector: (q) => els[/data-dher="([^"]+)"/.exec(q)[1]], addEventListener() {} } };
  const view = sandbox.DovahHeraldryFamily.create(mod, { t: (s) => s, onEdit() {}, onReset() {} });
  return { view, els };
}

const me = { key: 'player', name: 'Ysolde', role: 'me', svg: '<svg/>', blazon: 'Azure' };
const lydia = { key: 'Skyrim.esm|0xA2C94', name: 'Lydia', role: 'follower', svg: '<svg/>', blazon: 'Vert' };
const sofie = { key: 'Skyrim.esm|0x1A2B4', name: 'Sofie', role: 'child', order: 2, mark: 'crescent', editable: true, svg: '<svg/>' };
const shown = (els) => ['fam-onhub', 'fam-galonhub', 'fam-allonhub'].filter((n) => !els[n].hidden);

test('the Family view keeps the family and the gallery while DovahHub does not show them', () => {
  const { view, els } = loadFamily();
  assert.equal(view.show({ members: [sofie], gallery: [me, lydia] }), true);
  assert.equal(els['fam-members'].children.length, 1);
  assert.equal(els['fam-gallery-box'].hidden, false);
  assert.deepEqual(shown(els), []);
  // nobody at all: not offered
  assert.equal(view.show({ members: [], gallery: [me] }), false);
});

test('DovahHub takes the family (0.98.7): one line for them, the gallery stays', () => {
  const { view, els } = loadFamily();
  assert.equal(view.show({ members: [], onHub: true, gallery: [me, lydia] }), true);
  assert.deepEqual(shown(els), ['fam-onhub']);
  assert.equal(els['fam-gallery-box'].hidden, false);
  assert.equal(els['fam-empty'].hidden, true);
});

test('DovahHub takes both (0.99.0): the Family view is only the one-line pointer', () => {
  const { view, els } = loadFamily();
  assert.equal(view.show({ members: [], onHub: true, gallery: [], galleryOnHub: true }), true);
  assert.deepEqual(shown(els), ['fam-allonhub']);
  assert.equal(els['fam-gallery-box'].hidden, true);
  assert.equal(els['fam-couple'].hidden, true);
  assert.equal(els['fam-empty'].hidden, true);
  assert.equal(els['fam-members'].children.length, 0);
});

test('every pointer line is a catalogue key', () => {
  const keys = new Set(fs.readFileSync(path.join(ROOT, 'tools/localization/catalog.txt'), 'utf8').split(/\r?\n/)
    .filter((l) => l && !l.startsWith('#')).map((l) => l.split('|')[0]));
  const html = fs.readFileSync(path.join(PAGE, 'index.html'), 'utf8');
  for (const name of ['fam-onhub', 'fam-galonhub', 'fam-allonhub']) {
    const key = new RegExp(`data-dher="${name}" data-i18n="([^"]+)"`).exec(html)[1];
    assert.ok(keys.has(key), key);
  }
});
