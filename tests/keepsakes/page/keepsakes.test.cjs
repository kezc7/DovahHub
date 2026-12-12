// The Keepsakes tab outside the game: the scripts load, t() reads the generated tables, and every word the page
// shows is a catalogue key.   node --test tests/keepsakes/page/keepsakes.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const ROOT = path.resolve(__dirname, '../../..');
const PAGE = path.join(ROOT, 'web/modules/keepsakes');  // DHUB-217: DovahHub's page folder

function catalogueKeys() {
  return new Set(fs.readFileSync(path.join(ROOT, 'tools/keepsakes/localization/catalog.txt'), 'utf8').split(/\r?\n/)
    .filter((l) => l && !l.startsWith('#')).map((l) => l.split('|')[0]));
}

// DovahHub loads a module's scripts in name order: keepsakes.js before locales.js
function loadPage() {
  const sandbox = {};
  sandbox.globalThis = sandbox;
  vm.createContext(sandbox);
  for (const name of fs.readdirSync(PAGE).filter((f) => f.endsWith('.js')).sort()) {
    vm.runInContext(fs.readFileSync(path.join(PAGE, name), 'utf8'), sandbox, { filename: name });
  }
  return sandbox;
}

test('the page loads without DovahHub and exposes t()', () => {
  const page = loadPage();
  assert.ok(page.DovahKeepsakesPage);
  assert.deepEqual([...page.DovahKeepsakesPage.PAGES], ['trophies', 'posters', 'letters', 'walls']);
});

test('t() follows the language, and falls back to English', () => {
  const { t, setLanguage } = loadPage().DovahKeepsakesPage;
  setLanguage('de');
  assert.equal(t('Letters'), 'Briefe');
  setLanguage('ko');
  assert.equal(t('Trophies'), '전리품');
  setLanguage('xx');
  assert.equal(t('Trophies'), 'Trophies');
  setLanguage('fr');
  assert.equal(t('not a key'), 'not a key');
});

test('every data-i18n key in index.html is in the catalogue and translated in every language', () => {
  const keys = catalogueKeys();
  const html = fs.readFileSync(path.join(PAGE, 'index.html'), 'utf8');
  const used = [...html.matchAll(/data-i18n="([^"]*)"/g)].map((m) => m[1]);
  assert.ok(used.length > 10);
  const page = loadPage();
  for (const key of used) {
    assert.ok(keys.has(key), `${key} is not in the catalogue`);
    for (const code of ['fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko']) {
      assert.ok(page.DovahKeepsakesLocales[code][key], `${key} has no ${code} text`);
    }
  }
});

test('the page keeps DovahHub\'s style rules', () => {
  const css = fs.readFileSync(path.join(PAGE, 'keepsakes.css'), 'utf8');
  assert.doesNotMatch(css, /border-radius|@font-face|font-family|@import|#[0-9a-f]{3,6}\b|rgb\(/i);
  for (const rule of css.replace(/\/\*[\s\S]*?\*\//g, '').split('}').map((r) => r.trim()).filter(Boolean)) {
    assert.match(rule, /^\.dks\b/, `a rule outside .dks: ${rule.slice(0, 60)}`);
  }
  const html = fs.readFileSync(path.join(PAGE, 'index.html'), 'utf8');
  assert.doesNotMatch(html, /<script|<iframe|role="tab"/);
});

test('rows are taken only when they have an id and a title', () => {
  const { rowsFor } = loadPage().DovahKeepsakesPage;
  const state = { posters: { items: [{ id: 'hold:Rift', title: 'Bounty in The Rift', meta: 'Reward: 1,200 gold' }, { title: 'no id' }, null] } };
  const rows = rowsFor(state, 'posters');
  assert.equal(rows.length, 1);
  assert.equal(rows[0].id, 'hold:Rift');
  assert.deepEqual([...rowsFor({}, 'letters')], []);
});

test('t() shows a context key as its English', () => {
  const { t, setLanguage } = loadPage().DovahKeepsakesPage;
  setLanguage('en');
  assert.equal(t('Wanted#woman'), 'Wanted');
  setLanguage('fr');
  assert.equal(t('Wanted#woman'), 'Recherchée');
});

test('another save loading forgets the last one\'s rows and selections', () => {
  const { newView, forgetSave, rowsFor } = loadPage().DovahKeepsakesPage;
  const view = newView();
  view.state = { trophies: { items: [{ id: '1', title: 'Wolf' }] } };
  view.selected.trophies = '1';
  view.selected.letters = 'letter:2';
  const before = view.generation;
  forgetSave(view);
  assert.equal(view.state, null);
  assert.deepEqual(Object.keys(view.selected), []);
  assert.equal(rowsFor(view.state, 'trophies').length, 0);
  assert.ok(view.generation > before, 'a reply asked for before the reset is dropped');
});

// THEME (DHUB-70): the suite's kit, pinned as DovahHub pins it (tests/theme-kit-source.cjs). DHUB-217: the tab is built
// into DovahHub and wears DovahHub's own kit (web/theme), so it has no copy; these check that kit is still the one it was made for.
const KIT_PINS = {
  'theme/dovah-theme.css': 'ad38a0c64e9c32eb7e128f921fc71a327e9db5a96ce2169daf47ba2f37717814',
  'theme/fonts/BarlowCondensed-Regular.ttf': '583cec5da3b84bc4dc7c9c72e2a565c94d34e431518b19d7e250b7830ad5f996',
  'theme/fonts/BarlowCondensed-Medium.ttf': '262bd143292ce479ee0cd09a42b47ab173fca8e9c6eb5ed0b5c8a845bc371d17',
  'theme/fonts/BarlowCondensed-SemiBold.ttf': '7b619d14bc2327509a9ef32b0890f709626f7ecc9ff61191c2a4314c5499d2d9',
  'theme/fonts/OFL-BarlowCondensed.txt': '186d750eb496a4c17a76385f82be6aea2ac1cf2de074a811d63786cf374ea73f',
};

test('the theme kit is DovahHub\'s, unchanged', () => {
  const crypto = require('node:crypto');
  for (const [file, pin] of Object.entries(KIT_PINS)) {
    const bytes = fs.readFileSync(path.join(ROOT, 'web', file));
    // text is hashed with LF line ends, so a checkout that converts them still matches
    const text = file.endsWith('.css') || file.endsWith('.txt');
    const hash = crypto.createHash('sha256').update(text ? bytes.toString('utf8').replace(/\r\n/g, '\n') : bytes).digest('hex');
    assert.equal(hash, pin, `${file} is the pinned kit`);
  }
});

test('the tab wears DovahHub\'s theme: kit classes, the kit\'s tokens read, never set, no colours of its own', () => {
  const css = fs.readFileSync(path.join(PAGE, 'keepsakes.css'), 'utf8').replace(/\/\*[\s\S]*?\*\//g, '');
  assert.doesNotMatch(css, /--dv-[\w-]+\s*:/, 'keepsakes.css sets no --dv-* token: DovahHub\'s themes.css does');
  assert.doesNotMatch(css, /#[0-9a-f]{3,8}\b|\brgba?\(\s*\d|\bhsla?\(|(?<![\w-])(white|black|gold|red|green|blue|gray|grey)(?![\w-])/i, 'no hard-coded colours');
  const html = fs.readFileSync(path.join(PAGE, 'index.html'), 'utf8');
  for (const part of ['dv-page', 'dv-tabs', 'dv-tab', 'dv-kicker', 'dv-list', 'dv-panel']) {
    assert.match(html, new RegExp('class="[^"]*\\b' + part + '\\b'), `the tab uses .${part}`);
  }
  assert.doesNotMatch(html, /hearth-/, 'no DovahHub-only classes left from before the kit');
  const script = fs.readFileSync(path.join(PAGE, 'keepsakes.js'), 'utf8');
  assert.doesNotMatch(script, /hearth-/, 'the script builds kit parts too');
  for (const part of ['dv-row', 'dv-button', 'dv-heading']) assert.ok(script.includes(`'${part}'`), `the script uses .${part}`);
});

// DKS-38: players use a controller, and a native <select> opens nothing on a pad. The letter form's three choices are
// <button data-choice>s that DovahHub's list opens (DovahHubChoices.upgrade, DovahHub 0.99.12).
const CHOICES = ['write-to', 'write-purpose', 'write-home'];

// just enough of the DOM for useChoiceLists: elements with attributes, found by selector, replaced in place
function fakeElement(tag, attrs) {
  const el = { tagName: tag.toUpperCase(), className: attrs.class || '', attrs: Object.assign({}, attrs), replacedBy: null };
  el.getAttributeNames = () => Object.keys(el.attrs);
  el.getAttribute = (name) => el.attrs[name];
  el.setAttribute = (name, value) => { el.attrs[name] = String(value); };
  el.replaceWith = (other) => { el.replacedBy = other; };
  return el;
}
function fakeForm() {
  const buttons = CHOICES.map((name) => fakeElement('button', { type: 'button', class: 'dv-select', 'data-choice': '', 'data-dks': name }));
  return {
    buttons,
    scope: { querySelectorAll: (selector) => (selector === 'button[data-choice]' ? buttons : []) },
    doc: { createElement: (tag) => fakeElement(tag, {}) },
  };
}

test('the letter form has no native select: three choice buttons DovahHub\'s list opens', () => {
  const html = fs.readFileSync(path.join(PAGE, 'index.html'), 'utf8');
  assert.doesNotMatch(html, /<select\b/i);
  for (const name of CHOICES) {
    assert.match(html, new RegExp('<button type="button" class="dv-select" data-choice data-dks="' + name + '"><span hidden data-choice-options></span></button>'), name);
  }
  const script = fs.readFileSync(path.join(PAGE, 'keepsakes.js'), 'utf8');
  // the only select the script makes is the stand-in for a DovahHub before 0.99.12, inside useChoiceLists
  const made = [...script.matchAll(/createElement\('select'\)/g)];
  assert.equal(made.length, 1);
  const helper = script.slice(script.indexOf('function useChoiceLists'), script.indexOf('root.DovahKeepsakesPage ='));
  assert.ok(helper.includes("createElement('select')"));
  assert.match(script, /if \(!ui\) return;\s+useChoiceLists\(ui, root\.DovahHubChoices, document\);/);
  // emptied with replaceChildren (the choice button's options), never textContent (which would wipe its label too)
  for (const name of ['to', 'purpose', 'home']) {
    assert.match(script, new RegExp('\\b' + name + '\\.replaceChildren\\(\\);'), name);
    assert.doesNotMatch(script, new RegExp('\\b' + name + '\\.textContent = \'\''), name);
  }
});

test('with DovahHub\'s list, each choice button is upgraded in place', () => {
  const { useChoiceLists } = loadPage().DovahKeepsakesPage;
  const form = fakeForm();
  const upgraded = [];
  assert.equal(useChoiceLists(form.scope, { version: 3, upgrade: (button) => { upgraded.push(button.attrs['data-dks']); return button; } }, form.doc), 'list');
  assert.deepEqual(upgraded, CHOICES);
  for (const button of form.buttons) assert.equal(button.replacedBy, null);
});

test('a DovahHub before 0.99.12 (no upgrade) gets a plain select in each button\'s place, found by the same name', () => {
  const { useChoiceLists } = loadPage().DovahKeepsakesPage;
  for (const choices of [undefined, { version: 2, open() {}, button() {} }]) {
    const form = fakeForm();
    assert.equal(useChoiceLists(form.scope, choices, form.doc), 'select');
    form.buttons.forEach((button, i) => {
      const select = button.replacedBy;
      assert.ok(select, CHOICES[i]);
      assert.equal(select.tagName, 'SELECT');
      assert.equal(select.className, 'dv-select');
      assert.deepEqual(select.attrs, { 'data-dks': CHOICES[i] });
    });
  }
});

// DKS-50
test('a reply that couldn\'t be done is said in words; one that was done says nothing', () => {
  const { replyWords, setLanguage } = loadPage().DovahKeepsakesPage;
  setLanguage('en');
  assert.equal(replyWords('trophyTakeDown', {}), '');
  assert.equal(replyWords('trophyTakeDown', { ok: true }), '');
  assert.equal(replyWords('trophyMount', { queued: true }), '');
  assert.equal(replyWords('portraitOrder', { queued: true }), 'Waiting');
  assert.equal(replyWords('portraitOrder', { error: 'Full' }), 'Full');
  assert.equal(replyWords('trophyTakeDown', { error: 'Try again in a moment.' }), 'Try again in a moment.');
  assert.equal(replyWords('trophyMount', { message: 'home' }), 'Trophies are hung in a home you own. Go home first.');
  assert.equal(replyWords('trophyMount', { message: 'busy' }), 'Something else is being placed. Finish that first.');
  assert.match(replyWords('trophyTakeDown', null), /couldn't reach DovahHub Keepsakes/);
  setLanguage('de');
  assert.notEqual(replyWords('trophyMount', { message: 'busy' }), 'Something else is being placed. Finish that first.');
});

test('a danger action asks first: DovahHub\'s box with the DLL\'s words, else a second press', async () => {
  const { askFirst } = loadPage().DovahKeepsakesPage;
  const action = { label: 'Take down', danger: true, confirm: { text: 'Take the Frost Troll down from the wall?', yes: 'Take down', no: 'Keep it' } };
  assert.equal(await askFirst({ label: 'Move', danger: false }, null, false), true);
  let asked = null;
  assert.equal(await askFirst(action, (q) => { asked = q; return Promise.resolve(false); }, false), false);
  assert.deepEqual({ ...asked }, { text: 'Take the Frost Troll down from the wall?', yes: 'Take down', no: 'Keep it', danger: true });
  assert.equal(await askFirst(action, () => Promise.resolve(true), false), true);
  assert.equal(await askFirst(action, () => Promise.reject(new Error('closed')), false), false);
  assert.equal(await askFirst(action, null, false), false);  // no box: the first press only arms it
  assert.equal(await askFirst(action, null, true), true);
});

test('every danger action the page draws goes through askFirst', () => {
  const source = fs.readFileSync(path.join(PAGE, 'keepsakes.js'), 'utf8');
  const card = source.slice(source.indexOf('function card('), source.indexOf('function render('));
  assert.ok(card.includes('askFirst(action, confirm, pressed)'));
  assert.ok(card.indexOf('askFirst(') < card.indexOf('mod.call(action.request'));
  const composer = source.slice(source.indexOf('function openComposer('), source.indexOf('function closeComposer('));
  assert.ok(composer.includes('if (asked !== view.generation) return;'));
});

// DKS-55: letters by person
test('letters group by person, the chips filter their letters, a group line counts them all', () => {
  const page = loadPage().DovahKeepsakesPage;
  const state = { letters: { threads: [
    { id: 'Skyrim.esm|0xA2C94', name: 'Lydia', letters: 1, unread: 0 },
    { id: 'Skyrim.esm|0x13BAB', name: 'Ysolda', letters: 3, unread: 1 },
  ] } };
  const rows = [
    { id: 'letter:1', title: 'a', with: 'Skyrim.esm|0x13BAB', box: 'inbox', unread: true },
    { id: 'waiting:2', title: 'b', with: 'Skyrim.esm|0x13BAB', box: 'waiting' },
    { id: 'sent:3', title: 'c', with: 'Skyrim.esm|0x13BAB', box: 'sent' },
    { id: 'letter:4', title: 'd', with: 'Skyrim.esm|0xA2C94', box: 'inbox' },
  ];
  assert.deepEqual(Array.from(page.BOXES), ['inbox', 'waiting', 'sent', 'all']);
  const all = page.groupsFor(state, rows, 'all');
  assert.deepEqual(Array.from(all, (g) => g.thread.name), ['Lydia', 'Ysolda']);
  assert.equal(all[1].rows.length, 3);
  const sent = page.groupsFor(state, rows, 'sent');
  assert.deepEqual(Array.from(sent, (g) => g.thread.name), ['Ysolda'], 'a person with nothing in the box is left out');
  assert.equal(sent[0].rows[0].id, 'sent:3');
  assert.equal(page.threadMeta(state.letters.threads[1]), '3 letters · 1 unread');
  assert.equal(page.threadMeta(state.letters.threads[0]), '1 letter');
  assert.equal(page.groupsFor({}, rows, 'all').length, 0, 'no threads from an older DLL: the page shows its plain list');
});

// DKS-59: the Hall of Fame and inscriptions
test('hidden trophies come back on request; an inscription counts whole characters', () => {
  const page = loadPage().DovahKeepsakesPage;
  const rows = [{ id: 'trophy:1', title: 'a', pinned: true }, { id: 'trophy:2', title: 'b', hidden: true }, { id: 'trophy:3', title: 'c' }];
  assert.deepEqual(Array.from(page.hallRows(rows, false), (r) => r.id), ['trophy:1', 'trophy:3']);
  assert.equal(page.hallRows(rows, true).length, 3);
  assert.equal(page.characters('Killed at level 9 with three arrows left'), 40);
  assert.equal(page.characters('龍龍'), 2);
  assert.equal(page.characters('😀'), 1);
});

test('every word the page builds in its script is a catalogue key, and the new controls are there', () => {
  const keys = catalogueKeys();
  const script = fs.readFileSync(path.join(PAGE, 'keepsakes.js'), 'utf8');
  for (const m of script.matchAll(/\b(?:t|fill)\('([^']+)'/g)) {
    if (/^[a-z#]+$/.test(m[1])) continue;  // element names given to createElement through a helper, not words
    assert.ok(keys.has(m[1]), `"${m[1]}" is a catalogue key`);
  }
  for (const key of ['Pinned', 'Newest first', 'Save', 'Clear']) assert.ok(keys.has(key), key);
  const html = fs.readFileSync(path.join(PAGE, 'index.html'), 'utf8');
  for (const name of ['boxes', 'show-hidden', 'mark-row', 'mark-wall', 'mark-note']) assert.match(html, new RegExp(`data-dks="${name}"`), name);
  for (const box of ['inbox', 'waiting', 'sent', 'all']) assert.match(html, new RegExp(`data-dks-box="${box}"`), box);
});
