// DMN-42: DovahMenu's page comes back whole when Magelight loads it again. When the game runs short of video
// memory, Magelight releases every hidden view and loads its page again when it is next shown, or once memory has
// been back a while (the 20 Nov playthrough: released at 11:53, loaded again at 11:57 and 12:10). The new page has
// lost what the plugin sent it, so the plugin sends the whole state again on every DOM ready (Hub.cpp).
//
// These tests run the real index.html and its scripts in a small DOM (page-dom.cjs, copied byte for byte from
// Chronicle a1ae6e7, tests/page-dom.cjs), with a stand-in for the plugin that sends what Hub.cpp's Push sends. They
// play a session, release the page, load it again, and check it has everything the first load had; that the pad
// works on it; that a reload while the menu is shut doesn't open it; and that the message line comes back on a page
// loaded again while the menu is open. The last test reads Hub.cpp, so the stand-in can't drift from the plugin.
//
// Run: node --test tests/menu/page-reload.test.cjs (DovahHub's release script runs it; DHUB-214: the list's page is
// web/menu, served from PrismaUI/views/DovahHub/menu with DovahHub's theme kit beside it).

'use strict';

const {test} = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const path = require('node:path');
const {Document, Event, KeyboardEvent, Window} = require('./page-dom.cjs');

const ROOT = path.join(__dirname, '..', '..');
const VIEW = path.join(ROOT, 'web/menu');
const html = fs.readFileSync(path.join(VIEW, 'index.html'), 'utf8').replace(/^﻿/, '');
// The page's own scripts, in the order index.html loads them.
const scripts = [...html.matchAll(/<script src="([^"]+)"><\/script>/g)]
  .map(m => [m[1], fs.readFileSync(path.join(VIEW, m[1]), 'utf8').replace(/^﻿/, '')]);
const hubCpp = fs.readFileSync(path.join(ROOT, 'src/features/menu/Hub.cpp'), 'utf8');

// What the plugin knows, as in the 20 Nov playthrough: German, the controller in use, DovahStable and DovahWorks
// found at load, DovahHub's pages registered a second after the page's first load, and one MCM Helper hotkey hidden
// in [HiddenHotkeys].
const FOUND = [{id: 'DovahStable', name: 'DovahStable'}, {id: 'DovahWorks', name: 'DovahWorks'}];
const REGISTERED = [{id: 'DovahHub.people', name: 'DovahHub › People'}, {id: 'DovahHub.family', name: 'DovahHub › Family'}];
const HOTKEYS = [
  {id: 'OGaze:iHeadKey:General', mod: 'OGaze', label: 'Head tracking', key: 'G'},
  {id: 'OGaze:iPovKey:General', mod: 'OGaze', label: 'Look through their eyes', key: 'Y'},
  {id: 'Precision:uToggleKey:Keys', mod: 'Precision', label: 'Toggle hitbox display', key: 'Mouse 4'},
];

// The plugin's side, as Hub.cpp has it: the state it keeps, Push (sent on every DOM ready, on the page's ready call,
// at opening and after each change), and the message line, which every push sends while the menu is open
// (core/PageLoads.h's PageMessage). Magelight's calls for a released page go nowhere.
function plugin() {
  const native = {
    entries: [...FOUND], hidden: new Set(['precision:utogglekey:keys']), locale: 'de', pad: false, pinned: [], hiddenMods: new Set(),
    open: false, shown: false, loads: 0, log: [], message: {key: '', name: ''}, next: null, page: null,
    settings: [],  // DHUB-214: the rows whose mod has an MCM DovahHub's Mods tab reads ({id, mod})
  };
  native.state = () => {
    if (native.next) { native.message = native.next; native.next = null; }
    const state = {
      entries: native.entries,
      hotkeys: HOTKEYS.map(k => ({...k, hidden: native.hidden.has(k.id.toLowerCase())})),
      locale: native.locale, pad: native.pad, message: native.message.key,
      pinned: [...native.pinned], hiddenMods: [...native.hiddenMods], settings: native.settings,
    };
    if (native.message.name) state.messageValues = {name: native.message.name};
    return state;
  };
  native.push = () => native.page?.run(`window.dovahmenu && window.dovahmenu.setState(${JSON.stringify(native.state())});`);
  // Magelight's ViewDomReady for the view: counted, logged when it is a reload, then Push. Nothing else.
  native.domReady = () => {
    if (++native.loads > 1) {
      native.log.push(`DovahMenu: Magelight loaded the page again (reload ${native.loads - 1} this session); its mods, hotkeys, ` +
        `language and device are sent again, ${native.open ? 'and the menu stays open' : 'and the menu stays closed'}`);
    }
    native.push();
  };
  native.call = (name, argument) => {
    if (name === 'dovahmenu_ready') native.push();
    else if (name === 'dovahmenu_input' && argument === 'mouse') native.pad = false;  // DMN-45, no push
    else if (name === 'dovahmenu_close') native.close();
    else if (name === 'dovahmenu_hide') {
      const [id, on] = argument.split('\n');
      on === '1' ? native.hidden.add(id.toLowerCase()) : native.hidden.delete(id.toLowerCase());
      if (on === '1') native.pinned = native.pinned.filter(k => k !== 'hotkey:' + id.toLowerCase());
      native.push();
    } else if (name === 'dovahmenu_pin') {
      // Settings::SetPinned: at most 6, in pin order; a seventh sets the message line instead.
      const [key, on] = argument.split('\n');
      const lowerKey = key.toLowerCase();
      if (on === '1' && !native.pinned.includes(lowerKey)) {
        if (native.pinned.length >= 6) native.next = {key: 'error.pinsFull', name: ''};
        else native.pinned.push(lowerKey);
      } else if (on === '0') native.pinned = native.pinned.filter(k => k !== lowerKey);
      native.push();
    } else if (name === 'dovahmenu_hidemod') {
      const [id, on] = argument.split('\n');
      on === '1' ? native.hiddenMods.add(id.toLowerCase()) : native.hiddenMods.delete(id.toLowerCase());
      if (on === '1') native.pinned = native.pinned.filter(k => k !== 'mod:' + id.toLowerCase());
      native.push();
    }
  };
  // Hub::NoteInput: the device of a key or button press, sent to the open page only when it changed.
  native.noteInput = pad => {
    if (native.pad === pad) return;
    native.pad = pad;
    if (native.open) native.page?.run(`window.dovahmenu && window.dovahmenu.setPad(${pad});`);
  };
  native.openMenu = () => { native.open = true; native.shown = true; native.push(); };
  native.close = () => { native.open = false; native.shown = false; native.message = {key: '', name: ''}; };
  return native;
}

// Magelight loads the page: a new document and new scripts, the bridge, then ViewDomReady. Nothing of the last
// page is left.
function load(native) {
  const sent = [];
  const window = new Window();
  window.magelight = {send: (name, argument) => { sent.push({name, argument}); native.call(name, argument); }};
  const document = new Document(html, window);
  const context = vm.createContext({window, document, console: {log() {}, warn() {}, error() {}}});
  const page = {
    document, sent,
    run: script => vm.runInContext(script, context),
    key: key => document.dispatchEvent(new KeyboardEvent('keydown', {key, bubbles: true, cancelable: true})),
    rows: () => document.querySelectorAll('#list .dv-row'),
    selected: () => document.querySelector('#list .dv-row.is-selected, #list .dv-row.act-focused'),
    focusedAction: () => document.querySelector('#list .dv-row.act-focused .row-act.focused')?.dataset.act,
    text: id => document.getElementById(id).textContent,
  };
  native.page = page;
  for (const [name, source] of scripts) vm.runInContext(source, context, {filename: name});
  native.domReady();
  return page;
}

// Magelight releases the hidden view: the page and every call queued for it are gone.
const release = native => { native.page = null; };

// What the player sees, apart from where the selection is: a new page starts at the top with the hidden rows
// folded away, as the first one did.
function snapshot(page) {
  const d = page.document;
  return {
    lang: d.documentElement.lang,
    input: d.documentElement.dataset.meridianInput,
    stylesheets: d.querySelectorAll('link[rel=stylesheet]').map(l => l.getAttribute('href')),
    heading: d.querySelector('.heading').textContent,
    rows: page.rows().map(r => [r.dataset.id, r.textContent, r.classList.contains('is-hidden')]),
    sections: d.querySelectorAll('#list .section, #list .group').map(e => e.textContent),
    glyphs: [page.text('open-glyph'), page.text('close-glyph')],  // the labels follow the selected row
    message: page.text('message'),
  };
}

// A session up to the release: the first load, DovahHub's pages registered a second later, the menu opened on the
// pad, one hotkey row hidden and shown again, and the menu closed.
function play(native) {
  const page = load(native);
  native.entries = [...FOUND, ...REGISTERED];
  native.push();
  native.pad = true;
  native.openMenu();
  const iPov = page.rows().findIndex(r => r.dataset.id === 'hotkey:OGaze:iPovKey:General');
  for (let i = 0; i < iPov; i++) page.key('ArrowDown');
  page.key('ArrowRight');
  page.key('ArrowRight');
  page.key('Enter');   // hides it (Right: Pin, Right: Hide)
  page.key('ArrowDown');
  while (page.selected()?.dataset.id !== 'hotkeys:more') page.key('ArrowDown');
  page.key('Enter');   // "Show 2 hidden"
  while (page.selected()?.dataset.id !== 'hotkey:OGaze:iPovKey:General') page.key('ArrowUp');
  page.key('ArrowRight');
  page.key('ArrowRight');
  page.key('Enter');   // shows it again
  page.key('ArrowLeft');
  while (page.selected()?.dataset.id !== 'hotkeys:more') page.key('ArrowDown');
  page.key('Enter');   // "Hide hidden again": the list as the first load showed it
  page.key('Escape');  // B closes the menu
  return page;
}

test('a reload while the menu is shut brings back everything the first load had, and doesn\'t open the menu', () => {
  const native = plugin();
  const first = play(native);
  assert.equal(native.open, false);
  const before = snapshot(first);
  assert.ok(before.rows.some(r => r[0] === 'DovahHub.family'), 'the registered entries reached the first page');
  assert.ok(before.rows.some(r => r[0] === 'hotkeys:more'), 'the hidden Precision row is behind "Show 1 hidden"');
  assert.equal(before.lang, 'de');
  assert.equal(before.input, 'gamepad');

  release(native);
  const again = load(native);
  assert.deepEqual(snapshot(again), before, 'the reloaded page shows what the first one showed');
  assert.equal(again.text('open-label'), 'Öffnen', 'in German, on its first row (a mod): Open');
  assert.deepEqual(again.sent.map(s => s.name), ['dovahmenu_ready'], 'the reloaded page only says it is ready');
  assert.equal(native.open, false, 'the menu stays closed');
  assert.equal(native.shown, false, 'the view stays hidden');
  assert.equal(native.log.length, 1, 'one log line for the reload');
  assert.match(native.log[0], /loaded the page again \(reload 1 this session\).*stays closed/);
  assert.ok(before.stylesheets.includes('../theme/dovah-theme.css') && fs.existsSync(path.join(VIEW, '../theme/dovah-theme.css')),
    'the theme comes from the page itself, so a reload loads it again');

  // A second release and reload, as at 12:10.
  release(native);
  assert.deepEqual(snapshot(load(native)), before);
  assert.equal(native.log.length, 2);
  assert.match(native.log[1], /reload 2 this session/);
});

test('the pad works on a reloaded page', () => {
  const native = plugin();
  play(native);
  release(native);
  const page = load(native);
  native.openMenu();
  assert.equal(page.document.documentElement.dataset.meridianInput, 'gamepad');
  assert.equal(page.text('open-glyph'), 'A');
  const order = page.rows().map(r => r.dataset.id);
  assert.equal(page.selected().dataset.id, order[0], 'the first row has the pad\'s focus');
  assert.ok(page.selected().classList.contains('dv-focused'));
  const walked = [page.selected().dataset.id];
  for (let i = 1; i < order.length; i++) {
    page.key('ArrowDown');
    walked.push(page.selected().dataset.id);
  }
  assert.deepEqual(walked, order, 'd-pad down reaches every row in order');
  while (page.selected().dataset.id !== 'hotkey:OGaze:iHeadKey:General') page.key('ArrowUp');
  page.key('ArrowRight');
  assert.equal(page.focusedAction(), 'pin', 'd-pad right reaches the row\'s Pin');
  page.key('ArrowRight');
  assert.equal(page.focusedAction(), 'hide', 'and right again its Hide');
  page.key('Enter');
  assert.deepEqual(page.sent.at(-1), {name: 'dovahmenu_hide', argument: 'OGaze:iHeadKey:General\n1'}, 'A hides it');
  assert.ok(native.hidden.has('ogaze:iheadkey:general'));
  page.key('ArrowLeft');
  while (page.selected().dataset.id !== 'DovahHub.people') page.key('ArrowUp');
  page.key('Enter');
  assert.deepEqual(page.sent.at(-1), {name: 'dovahmenu_open', argument: 'DovahHub.people'}, 'A opens a registered entry');
  page.key('Escape');
  assert.equal(page.sent.at(-1).name, 'dovahmenu_close', 'B closes the menu');
});

test('a page loaded again as the menu opens shows the message line', () => {
  const native = plugin();
  play(native);
  // A launch that didn't open its menu: the plugin sets the message, then opens DovahMenu again. Magelight had
  // released the view, so the opening push goes nowhere; the page loads as it is shown.
  release(native);
  native.next = {key: 'error.notOpened', name: 'Devotion'};
  native.openMenu();
  const page = load(native);
  assert.ok(page.text('message').includes('Devotion'), 'the reloaded page shows the message with its name');
  assert.match(native.log.at(-1), /stays open/);
  page.key('Escape');
  release(native);
  assert.equal(snapshot(load(native)).message, '', 'once the menu has closed, a reload shows no message');
});

// DMN-45: open on the pad, move the mouse, press a pad button: the prompts are A / B again. The plugin's
// NoteInput only tells the page when the device it has on record changes, so the page must tell it about the mouse.
test('after the mouse moved, a pad press brings the A / B prompts back, and a push doesn\'t undo the mouse', () => {
  const native = plugin();
  const page = load(native);
  native.pad = true;
  native.openMenu();
  assert.equal(page.text('open-glyph'), 'A');
  page.document.dispatchEvent(new Event('mousemove', {bubbles: true}));
  assert.equal(page.text('open-glyph'), 'Enter', 'the mouse shows Enter / Esc');
  assert.deepEqual(page.sent.at(-1), {name: 'dovahmenu_input', argument: 'mouse'}, 'and tells the plugin');
  assert.equal(native.pad, false);
  native.push();  // e.g. after a click on Hide
  assert.equal(page.text('open-glyph'), 'Enter', 'a later push keeps Enter / Esc');
  native.noteInput(true);  // a pad press
  assert.equal(page.text('open-glyph'), 'A', 'the pad press shows A / B again');
  page.document.dispatchEvent(new Event('mousemove', {bubbles: true}));
  page.document.dispatchEvent(new Event('mousemove', {bubbles: true}));
  assert.equal(page.sent.filter(s => s.name === 'dovahmenu_input').length, 2, 'one message per switch, not per move');

  const call = hubCpp.slice(hubCpp.indexOf('if (a_call->name == "input")'), hubCpp.indexOf('} else if (a_call->name == "log")'));
  assert.match(call, /g_pad = false;/, 'Hub.cpp records the mouse');
  assert.doesNotMatch(call, /Push\(\)/, 'without a push');
  assert.match(hubCpp, /RegisterJSListenerEx\(g_view, "dovahmenu_input", &OnPageInput/, 'Hub.cpp listens for it');
  const note = hubCpp.slice(hubCpp.indexOf('void NoteInput(bool a_pad)'), hubCpp.indexOf('bool IsOpen()'));
  assert.match(note, /g_pad\.exchange\(a_pad\) == a_pad/, 'NoteInput tells the page only on a change, as the stand-in assumes');
});

// DMN-48: with the focus on a hotkey row's Hide button, a click on the row's label presses the hotkey.
test('a click on a hotkey row presses it, even with its Hide button focused', () => {
  const native = plugin();
  const page = load(native);
  native.pad = true;
  native.openMenu();
  const index = page.rows().findIndex(r => r.dataset.id === 'hotkey:OGaze:iHeadKey:General');
  for (let i = 0; i < index; i++) page.key('ArrowDown');
  page.key('ArrowRight');
  assert.equal(page.focusedAction(), 'pin', 'Right put the focus on the row\'s first button, Pin');
  const row = page.rows()[index];
  row.dispatchEvent(new Event('mouseenter'));
  row.querySelector('.hotkey-label').click();
  assert.deepEqual(page.sent.at(-1), {name: 'dovahmenu_hotkey', argument: 'OGaze:iHeadKey:General'}, 'the click pressed it');
  assert.ok(!page.sent.some(s => s.name === 'dovahmenu_hide'), 'nothing was hidden');
  row.querySelector('.hotkey-hide').click();
  assert.deepEqual(page.sent.at(-1), {name: 'dovahmenu_hide', argument: 'OGaze:iHeadKey:General\n1'}, 'the Hide button still hides');
});

// DMN-55: the list wraps on a fresh press, stops on a held one, and Tab / Shift+Tab hop between groups.
test('Up and Down wrap on a fresh press, and Tab hops between the mods and each mod\'s hotkeys', () => {
  const native = plugin();
  const page = load(native);
  native.pad = true;
  native.openMenu();
  const order = page.rows().map(r => r.dataset.id);
  const press = (key, more = {}) => page.document.dispatchEvent(new KeyboardEvent('keydown', {key, bubbles: true, cancelable: true, ...more}));
  assert.equal(page.selected().dataset.id, order[0]);
  press('ArrowUp', {repeat: true});
  assert.equal(page.selected().dataset.id, order[0], 'a held Up stays on the first row');
  press('ArrowUp');
  assert.equal(page.selected().dataset.id, order.at(-1), 'a fresh Up on the first row goes to the last');
  press('ArrowDown', {repeat: true});
  assert.equal(page.selected().dataset.id, order.at(-1), 'a held Down stays on the last row');
  press('ArrowDown');
  assert.equal(page.selected().dataset.id, order[0], 'a fresh Down on the last row goes to the first');
  // The groups: the mods, OGaze's two shown hotkeys, then "Show 1 hidden" (Precision's row is hidden).
  const ogaze = order.indexOf('hotkey:OGaze:iHeadKey:General');
  const more = order.indexOf('hotkeys:more');
  press('Tab');
  assert.equal(page.selected().dataset.id, order[ogaze], 'Tab goes from the mods to the first hotkey');
  press('Tab');
  assert.equal(page.selected().dataset.id, order[more], 'then to the next group');
  press('Tab');
  assert.equal(page.selected().dataset.id, order[0], 'and back round to the first mod');
  press('Tab', {shiftKey: true});
  assert.equal(page.selected().dataset.id, order[more], 'Shift+Tab from the first row goes to the last group');
  press('ArrowUp');
  press('Tab', {shiftKey: true});
  assert.equal(page.selected().dataset.id, order[ogaze], 'Shift+Tab inside a group goes to its first row');
  assert.ok(!page.sent.some(s => s.name === 'dovahmenu_open' || s.name === 'dovahmenu_hotkey'), 'moving never opens or presses anything');
});

// DMN-59: Right then A pins a row; it moves to a Pinned group at the top and the selection follows it; a seventh pin is
// refused with the message line.
test('a pinned mod or hotkey moves to the top, and stays selected', () => {
  const native = plugin();
  const page = load(native);
  native.pad = true;
  native.openMenu();
  const text = id => page.document.getElementById(id).textContent;
  while (page.selected().dataset.id !== 'DovahWorks') page.key('ArrowDown');
  assert.equal(text('hide-label'), 'Anheften', 'on a mod row the side prompt says Pin (German)');
  page.key('ArrowRight');
  assert.equal(page.focusedAction(), 'pin');
  assert.equal(text('open-label'), 'Anheften', 'A pins');
  assert.equal(text('hide-label'), 'Ausblenden', '→ Hide');
  page.key('Enter');
  assert.deepEqual(page.sent.at(-1), {name: 'dovahmenu_pin', argument: 'mod:dovahworks\n1'});
  assert.equal(page.rows()[0].dataset.id, 'pin:mod:dovahworks', 'DovahWorks is the first row');
  assert.equal(page.selected().dataset.id, 'pin:mod:dovahworks', 'and still selected');
  const sections = page.document.querySelectorAll('#list .section').map(s => s.dataset.section);
  assert.deepEqual(sections.slice(0, 2), ['pinned', 'mods'], 'a Pinned heading, then Mods');
  assert.ok(!page.rows().some(r => r.dataset.id === 'DovahWorks'), 'not twice');
  // A hotkey too: it shows its mod's name and its key.
  page.key('Escape'); native.close(); native.openMenu();
  while (page.selected().dataset.id !== 'hotkey:OGaze:iHeadKey:General') page.key('ArrowDown');
  page.key('ArrowRight'); page.key('Enter');
  assert.deepEqual(page.rows().slice(0, 2).map(r => r.dataset.id), ['pin:mod:dovahworks', 'pin:hotkey:ogaze:iheadkey:general'], 'pins in pin order');
  assert.ok(page.rows()[1].textContent.includes('OGaze') && page.rows()[1].querySelector('.hotkey-key').textContent === 'G');
  // Unpin: Right on a pinned row says Unpin.
  page.key('ArrowLeft'); page.key('Home'); page.key('ArrowRight');
  assert.equal(page.focusedAction(), 'unpin');
  page.key('Enter');
  assert.deepEqual(page.sent.at(-1), {name: 'dovahmenu_pin', argument: 'mod:dovahworks\n0'});
  assert.ok(page.rows().some(r => r.dataset.id === 'DovahWorks') && page.rows()[0].dataset.id === 'pin:hotkey:ogaze:iheadkey:general');
  // Six is the most.
  native.pinned = ['mod:a', 'mod:b', 'mod:c', 'mod:d', 'mod:e', 'hotkey:ogaze:iheadkey:general'];
  native.push();
  while (page.selected().dataset.id !== 'DovahStable') page.key('ArrowDown');
  page.key('ArrowRight'); page.key('Enter');
  assert.ok(text('message').includes('6'), 'a seventh pin says to unpin one first');
  assert.equal(native.pinned.length, 6);
  assert.ok(!page.sent.some(s => s.name === 'dovahmenu_open' || s.name === 'dovahmenu_hotkey'), 'pinning opens and presses nothing');
});

// DMN-60: Right twice then A hides a mod; "Show 1 hidden" at the end of the mods brings it back, dimmed, and it can
// still be opened from there.
test('a hidden mod leaves the list, and comes back behind "Show N hidden"', () => {
  const native = plugin();
  const page = load(native);
  native.pad = true;
  native.openMenu();
  while (page.selected().dataset.id !== 'DovahStable') page.key('ArrowDown');
  page.key('ArrowRight'); page.key('ArrowRight');
  assert.equal(page.focusedAction(), 'hide');
  page.key('Enter');
  assert.deepEqual(page.sent.at(-1), {name: 'dovahmenu_hidemod', argument: 'DovahStable\n1'});
  const ids = page.rows().map(r => r.dataset.id);
  assert.ok(!ids.includes('DovahStable'), 'gone from the list');
  assert.equal(ids[ids.indexOf('DovahWorks') + 1], 'mods:more', 'the mods end with "Show 1 hidden"');
  while (page.selected().dataset.id !== 'mods:more') page.key('ArrowDown');
  page.key('Enter');
  const back = page.rows().find(r => r.dataset.id === 'DovahStable');
  assert.ok(back && back.classList.contains('is-hidden'), 'shown again, dimmed');
  while (page.selected().dataset.id !== 'DovahStable') page.key('ArrowUp');
  page.key('Enter');
  assert.deepEqual(page.sent.at(-1), {name: 'dovahmenu_open', argument: 'DovahStable'}, 'a hidden mod still opens');
  page.key('ArrowRight'); page.key('ArrowRight');
  assert.equal(page.focusedAction(), 'unhide');
  page.key('Enter');
  assert.ok(page.rows().some(r => r.dataset.id === 'DovahStable' && !r.classList.contains('is-hidden')) && !page.rows().some(r => r.dataset.id === 'mods:more'),
    'unhidden: back in its place, and no "Show hidden" row');
});

// DMN-61 and DMN-58: a custom group says where it came from, and the line under the rule counts the rows.
test('custom hotkeys say "from DovahHub-Menu.ini", and the overview line counts mods and hotkeys', () => {
  const native = plugin();
  const page = load(native);
  native.locale = 'en';
  const keys = HOTKEYS.concat([{id: 'custom:Photo Mode:Toggle photo mode', mod: 'Photo Mode', label: 'Toggle photo mode', key: 'F12', custom: true}]);
  native.state = (base => () => ({...base(), hotkeys: keys.map(k => ({...k, hidden: native.hidden.has(k.id.toLowerCase())}))}))(native.state);
  native.openMenu();
  const groups = page.document.querySelectorAll('#list .group').map(g => g.textContent);
  assert.ok(groups.includes('Photo Modefrom DovahHub-Menu.ini'), 'the custom group notes DovahHub-Menu.ini');
  assert.ok(groups.includes('OGaze'), 'an MCM Helper group doesn\'t');
  const line = page.document.getElementById('overview').textContent;
  assert.ok(line.includes('2 mods') && line.includes('3 hotkeys') && line.includes('Tab'), `the overview line: ${line}`);
});

// DHUB-214: a mod whose MCM DovahHub's Mods tab reads has "Settings" first among its row's buttons; it asks the plugin for
// that mod's settings (Hub.cpp closes the list, then DovahHub opens on the Mods tab at it). Other rows are as they were.
test('a mod with settings in DovahHub has a Settings button before Pin', () => {
  const native = plugin();
  native.locale = 'en';
  native.settings = [{id: 'DovahWorks', mod: 'DovahWorks'}];
  const page = load(native);
  native.openMenu();
  while (page.selected().dataset.id !== 'DovahWorks') page.key('ArrowDown');
  page.key('ArrowRight');
  assert.equal(page.focusedAction(), 'modSettings', 'Right reaches Settings first');
  assert.equal(page.text('open-label'), 'Settings');
  page.key('Enter');
  assert.deepEqual(page.sent.at(-1), {name: 'dovahmenu_settings', argument: 'DovahWorks'}, 'it asks for that mod\'s settings');
  page.key('ArrowRight');
  assert.equal(page.focusedAction(), 'pin', 'then Pin, as before');
  page.key('ArrowLeft'); page.key('ArrowLeft');
  while (page.selected().dataset.id !== 'DovahStable') page.key('ArrowUp');
  page.key('ArrowRight');
  assert.equal(page.focusedAction(), 'pin', 'a mod without settings starts at Pin');
  assert.match(hubCpp, /RegisterJSListenerEx\(g_view, "dovahmenu_settings", &OnPageSettings/, 'Hub.cpp listens for it');
});

// DHUB-214: a page only Magelight's own list opens (Catalog's MagelightListed; ToJson sends opensFrom "pageUp") is a
// mod row like the others, with a second line saying where it opens. The pad reaches it; A shows where to open it and
// sends no open; Pin and Hide work on it; and a reloaded page shows it again, as it was.
test('a page only Magelight\'s list opens is a row that says to open it from PageUp, by pad, and after a reload', () => {
  const native = plugin();
  native.locale = 'en';
  native.entries = [...FOUND, {id: 'Notebook', name: 'Notebook', opensFrom: 'pageUp'}];
  native.pad = true;
  let page = load(native);
  native.openMenu();
  const row = () => page.rows().find(r => r.dataset.id === 'Notebook');
  assert.ok(row(), 'the row is listed with the other mods');
  assert.ok(row().classList.contains('mod'), 'in the mod rows\' style');
  assert.equal(row().querySelector('.name').textContent, 'Notebook');
  assert.equal(row().querySelector('.hotkey-shared').textContent, "Opens from Magelight's own list: PageUp", 'its second line says where it opens');
  assert.equal(page.rows().find(r => r.dataset.id === 'DovahStable').querySelector('.hotkey-shared') ?? null, null, 'the other mods have no such line');
  while (page.selected().dataset.id !== 'Notebook') page.key('ArrowDown');
  assert.equal(page.text('open-glyph'), 'A');
  assert.equal(page.text('open-label'), 'Where it opens', 'A says what it does there');
  const before = page.sent.length;
  page.key('Enter');
  const sent = page.sent.slice(before);
  assert.ok(!sent.some(s => s.name === 'dovahmenu_open'), 'picking it never asks the plugin to open it');
  assert.deepEqual(sent.map(s => s.name), ['dovahmenu_log'], 'it is only logged');
  assert.equal(page.text('message'), "Notebook opens only from Magelight's own list. Close this list, then press PageUp.", 'the message line says where');
  assert.equal(native.open, true, 'and the list stays open');
  page.key('ArrowRight');
  assert.equal(page.focusedAction(), 'pin', 'Right reaches Pin, as on any mod');
  page.key('Enter');
  assert.deepEqual(native.pinned, ['mod:notebook'], 'it can be pinned');
  assert.equal(page.rows()[0].dataset.id, 'pin:mod:notebook', 'and moves to the top');
  assert.ok(page.rows()[0].querySelector('.hotkey-shared'), 'still saying where it opens');

  native.locale = 'de';
  release(native);
  page = load(native);
  native.push();
  const again = page.rows()[0];
  assert.equal(again.dataset.id, 'pin:mod:notebook', 'a reloaded page has it pinned at the top');
  assert.equal(again.querySelector('.hotkey-shared').textContent, 'Öffnet über Magelights eigene Liste: PageUp', 'in the player\'s language');
  const plain = hubCpp.slice(hubCpp.indexOf('bool BeginLaunch('), hubCpp.indexOf('bool BeginHotkey('));
  assert.match(plain, /OpenMethod::MagelightListed[\s\S]*?return false;/, 'Hub.cpp refuses to launch it if asked anyway');
});

// DHUB-252: a heading (Pinned, Mods, Hotkeys) and a mod's name over its hotkeys are labels, not rows: the d-pad, the
// arrows and Tab only ever land on rows, and hub.css never gives a heading a row's hover, selection or ring.
test('headings are labels: the pad and the keyboard skip them, and they never look selectable', () => {
  const native = plugin();
  native.pinned = ['mod:dovahworks', 'hotkey:ogaze:iheadkey:general'];
  const page = load(native);
  native.pad = true;
  native.openMenu();
  const d = page.document;
  const heads = d.querySelectorAll('#list .section, #list .group');
  assert.deepEqual(d.querySelectorAll('#list .section').map(s => s.dataset.section), ['pinned', 'mods', 'hotkeys'], 'all three headings are drawn');
  assert.ok(heads.length >= 4, 'and a mod name over its hotkeys');
  for (const h of heads) {
    assert.ok(!h.classList.contains('dv-row') && h.getAttribute('role') === 'presentation' && h.dataset.id === undefined && h.dataset.index === undefined,
      `"${h.textContent}" is not a row: no kit row class, no option role, no index`);
  }
  const order = page.rows().map(r => r.dataset.id);
  const seen = [page.selected().dataset.id];
  for (let i = 1; i < order.length; i++) {
    page.key('ArrowDown');
    const on = page.selected();
    assert.ok(on && on.classList.contains('dv-row') && !on.classList.contains('section') && !on.classList.contains('group'), 'the d-pad lands on a row');
    seen.push(on.dataset.id);
  }
  assert.deepEqual(seen, order, `d-pad down walks the ${order.length} rows in order and stops on no heading`);
  page.key('ArrowDown');
  assert.equal(page.selected().dataset.id, order[0], 'and wraps from the last row to the first');
  for (let i = 0; i < 6; i++) {
    page.key('Tab');
    assert.ok(page.selected().classList.contains('dv-row'), 'Tab lands on a row too');
  }
  assert.ok(!heads.some(h => h.classList.contains('is-selected') || h.classList.contains('dv-focused') || h.classList.contains('act-focused')),
    'no heading ever takes the selection or the ring');

  const css = fs.readFileSync(path.join(VIEW, 'hub.css'), 'utf8').replace(/\/\*[\s\S]*?\*\//g, '');
  const rules = [...css.matchAll(/([^{}]+)\{([^}]*)\}/g)].map(m => ({selector: m[1].trim(), body: m[2]}));
  const headingRules = rules.filter(r => /\.(section|group)\b/.test(r.selector));
  for (const r of headingRules) {
    assert.doesNotMatch(r.selector, /:hover|:focus|is-selected|dv-focused|act-focused|aria-selected|dv-row/, `${r.selector}: no row state on a heading`);
  }
  const rule = name => rules.find(r => r.selector === name).body;
  const size = body => parseFloat(body.match(/font:\s*\d+\s+([\d.]+)rem/)[1]);
  assert.match(rule('.section'), /pointer-events:\s*none/, 'the mouse passes over a heading');
  assert.match(rule('.group'), /pointer-events:\s*none/, 'and over a mod name over its hotkeys');
  assert.ok(size(rule('.section')) < 1.12 * .75 && size(rule('.group')) < 1.12 * .75, 'headings are well under the rows\' 1.12rem');
  assert.match(rule('.section'), /justify-content:\s*center|text-align:\s*center/, 'a heading sits in the middle; rows are left-aligned');
});

test('the stand-in sends what Hub.cpp sends, and Hub.cpp\'s reload never opens the menu', () => {
  const push = hubCpp.slice(hubCpp.indexOf('void Push()'), hubCpp.indexOf('void Hide()'));
  const keys = [...push.matchAll(/state\["(\w+)"\]/g)].map(m => m[1]).sort();
  const native = plugin();
  native.next = {key: 'error.notOpened', name: 'Devotion'};
  assert.deepEqual(Object.keys(native.state()).sort(), keys, 'the same state fields as Push');
  assert.match(push, /window\.dovahmenu && window\.dovahmenu\.setState\(/, 'the same call as Push');

  const at = hubCpp.indexOf('case ML::Event::ViewDomReady:');
  const domReady = hubCpp.slice(at, hubCpp.indexOf('break;', at));
  const ready = hubCpp.slice(hubCpp.indexOf('if (a_call->name == "ready")'), hubCpp.indexOf('} else if (a_call->name == "open")'));
  for (const [what, body] of [['ViewDomReady', domReady], ['the page\'s ready call', ready]]) {
    assert.match(body, /Push\(\);/, `${what} sends the state`);
    assert.doesNotMatch(body, /Open\(|ShowView|RequestUIMode|BindHotkey|Launch/, `${what} never opens or shows anything`);
  }
  assert.match(domReady, /g_loads\.Loaded\(\)/, 'ViewDomReady counts the loads');
  assert.match(domReady, /logger::info\("DovahMenu: Magelight loaded the page again \(reload \{\} this session\)/, 'and logs a reload');
});
