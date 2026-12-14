// The Herald page's layer table against the real C++ (dovahheraldry-relay): every option of every layer, for a few
// hundred rolled arms, is arms the DLL accepts, and every label the page shows is a catalogue key.
//   node --test tests/page/herald.test.cjs   (needs the relay built: xmake build dovahheraldry-relay)
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const { spawn } = require('node:child_process');
const readline = require('node:readline');

const ROOT = path.resolve(__dirname, '../../..');
const PAGE = path.join(ROOT, 'web/modules/heraldry');
const RELAY = path.join(ROOT, 'build/windows/x64/release/heraldry-relay.exe');

function loadPage() {
  const sandbox = { setTimeout: () => 0 };
  sandbox.globalThis = sandbox;
  vm.createContext(sandbox);
  vm.runInContext(fs.readFileSync(path.join(PAGE, 'locales.js'), 'utf8'), sandbox);
  vm.runInContext(fs.readFileSync(path.join(PAGE, 'herald.js'), 'utf8'), sandbox);
  return sandbox;
}

function catalogueKeys() {
  return new Set(fs.readFileSync(path.join(ROOT, 'tools/heraldry/localization/catalog.txt'), 'utf8').split(/\r?\n/)
    .filter((l) => l && !l.startsWith('#')).map((l) => l.split('|')[0]));
}

function relay() {
  const child = spawn(RELAY, [], { stdio: ['pipe', 'pipe', 'ignore'] });
  const queue = [];
  readline.createInterface({ input: child.stdout }).on('line', (line) => queue.shift()(JSON.parse(line)));
  return {
    ask: (request, payload) => new Promise((resolve) => { queue.push(resolve); child.stdin.write(JSON.stringify({ request, payload }) + '\n'); }),
    close: () => child.stdin.end(),
  };
}

test('every layer option is arms the DLL accepts, with a translated label', { skip: !fs.existsSync(RELAY) && 'the relay is not built' }, async () => {
  const page = loadPage();
  const { LAYERS } = page.DovahHeraldryPage;
  const keys = catalogueKeys();
  const r = relay();
  try {
    let checked = 0;
    let arms = (await r.ask('state', {})).arms;
    for (let i = 0; i < 300; ++i) {
      for (const layer of LAYERS) {
        assert.ok(keys.has(layer.label), `layer label ${layer.label} is not in the catalogue`);
        if (layer.when && !layer.when(arms)) continue;
        const options = layer.options(arms);
        for (const [label] of options) assert.ok(keys.has(label), `${layer.id}: option label ${label} is not in the catalogue`);
        const reply = await r.ask('render', { specs: options.map((o) => o[1]), first: 0 });
        assert.ok(!reply.error, `${layer.id} on ${JSON.stringify(arms)}: ${reply.error}`);
        checked += options.length;
      }
      arms = (await r.ask('roll', { arms, locks: {} })).arms;
    }
    assert.ok(checked > 10000, `only ${checked} options checked`);
  } finally {
    r.close();
  }
});

test('another save or a new game: the page forgets the undo history, locks and choices (SAVE-LEAK)', { skip: !fs.existsSync(RELAY) && 'the relay is not built' }, async () => {
  const { newGame } = loadPage().DovahHeraldryPage;
  const state = { history: [], locks: {}, layer: 'shape', actor: 'player', difference: 'none', game: null };
  const r = relay();
  try {
    // the first state seen: nothing to forget
    const first = await r.ask('state', {});
    assert.equal(typeof first.game, 'number');
    assert.equal(newGame(state, first.game), false);
    // edits in this game
    state.history.push(first.arms);
    state.locks = { field: true };
    state.layer = 'charge';
    state.actor = 'Skyrim.esm|0xA2C94';
    // the same game again (the tab shown again): kept
    assert.equal(newGame(state, (await r.ask('state', {})).game), false);
    assert.equal(state.history.length, 1);
    // another game: forgotten
    assert.equal(newGame(state, first.game + 1), true);
    assert.equal(state.history.length, 0);  // the page's own arrays: another realm, so no deepEqual
    assert.equal(Object.keys(state.locks).length, 0);
    assert.equal(state.layer, 'shape');
    assert.equal(state.actor, 'player');
    // an old DLL without the number: nothing forgotten, nothing broken
    state.history.push(first.arms);
    assert.equal(newGame(state, undefined), false);
    assert.equal(state.history.length, 1);
  } finally {
    r.close();
  }
});

// DHR-89: claws and a tongue on a pack's charge whose drawing has them
test("a pack's charge keeps its tongue and claws when its drawing has them", () => {
  const page = loadPage().DovahHeraldryPage;
  page.setPacks([{ id: 'pack:beasts/griffin', label: 'Griffin', armed: false, langued: true }]);
  assert.equal(page.takes('wolfRampant', 'armed'), true);
  assert.equal(page.takes('tower', 'armed'), false);
  assert.equal(page.takes('pack:beasts/griffin', 'langued', true), true);
  assert.equal(page.takes('pack:beasts/griffin', 'armed', true), false);
  // a pack that isn't loaded: what it bears is kept, nothing is offered
  assert.equal(page.takes('pack:other/thing', 'langued'), true);
  assert.equal(page.takes('pack:other/thing', 'langued', true), false);
  const arms = { shape: 'heater', field: { division: 'plain', tinctures: ['azure'] }, ordinaries: [],
    charges: [{ id: 'pack:beasts/griffin', tincture: 'or', count: 1, place: 'field', arrangement: 'single', langued: 'gules', armed: 'gules' }] };
  const tidy = page.tidy(JSON.parse(JSON.stringify(arms)));
  assert.equal(tidy.charges[0].langued, 'gules');
  assert.equal(tidy.charges[0].armed, undefined);
  page.setPacks([]);
});

// DHR-91: the drawing of "Draw a charge" is this game's too
test('another save forgets the drawn charge in progress', () => {
  const { newGame } = loadPage().DovahHeraldryPage;
  const state = { history: [], locks: {}, layer: 'shape', actor: 'player', difference: 'none', game: 1, drawing: [true, false], paintDraft: {} };
  assert.equal(newGame(state, 1), false);
  assert.ok(state.drawing, 'kept in the same game');
  assert.equal(newGame(state, 2), true);
  assert.equal(state.drawing, null);
  assert.equal(state.paintDraft, null);
});

test('the pickers whose choice is small show a close-up of it, which the DLL draws (DHR-43)', { skip: !fs.existsSync(RELAY) && 'the relay is not built' }, async () => {
  const { LAYERS, CLOSE_UP } = loadPage().DovahHeraldryPage;
  const ids = LAYERS.map((l) => l.id);
  for (const id of ['onChief', 'chiefColour', 'chiefCount', 'chiefLine', 'fieldLine', 'ordinaryLine']) assert.ok(CLOSE_UP[id], `${id} has no close-up`);
  for (const id of Object.keys(CLOSE_UP)) assert.ok(ids.includes(id), `${id} is not a layer`);
  const r = relay();
  try {
    const arms = { v: 1, shape: 'heater', field: { division: 'perPale', tinctures: ['or', 'azure'] }, ordinaries: [{ type: 'fess', tincture: 'gules' }, { type: 'chief', tincture: 'argent' }], charges: [{ id: 'tree', count: 3, tincture: 'vert', place: 'onChief' }] };
    for (const view of new Set(Object.values(CLOSE_UP))) {
      const reply = await r.ask('render', { specs: [arms], first: 0, view });
      assert.ok(!reply.error && reply.svgs.length === 1, view);
      // DHR-50: the achievement isn't a close-up but the whole achievement, the shield inside it
      if (view === 'achievement') assert.ok(reply.svgs[0].startsWith('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 600 560"'), 'achievement drew no achievement');
      else assert.ok(!reply.svgs[0].includes('viewBox="0 0 200 240"'), `${view} drew the whole shield`);
    }
  } finally {
    r.close();
  }
});

test('every catalogue key has all nine translations in locales.js', () => {
  const page = loadPage();
  const keys = catalogueKeys();
  for (const lang of ['fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko'])
    for (const key of keys) assert.ok(page.DovahHeraldryLocales[lang][key], `${lang}: ${key}`);
});

test('DHR-115: changes carry the page\'s game, reads do not, and an answer from another game loads the page again', async () => {
  const page = loadPage().DovahHeraldryPage;
  const sent = [];
  let reloads = 0;
  const state = { game: 7 };
  // DHUB-243: frozen, as DovahHub's makeApi gives it (web/modules.js), with root a getter
  const mod = Object.freeze({ get root() { return 'kept'; }, call: async (name, payload) => { sent.push([name, payload]); return name === 'set' && payload.game === 7 ? { error: 'game' } : { ok: true }; } });
  const guarded = page.saveGuarded(mod, state, () => { reloads += 1; });
  assert.equal(guarded.root, 'kept', 'the module\'s other fields are still there');
  assert.notEqual(guarded.call, mod.call, 'the guarded call is its own, and the frozen module is left as it was');
  for (const name of page.SAVE_CHANGES) await guarded.call(name, { a: 1 });
  assert.ok(sent.every(([, payload]) => payload.game === 7 && payload.a === 1));
  await guarded.call('render', { a: 1 });
  assert.equal(sent.at(-1)[1].game, undefined, 'a read carries no game');
  assert.equal(reloads, 1, 'the set from another game loaded the page again');
  state.game = null;
  await guarded.call('set', { a: 2 });
  assert.equal(sent.at(-1)[1].game, undefined, 'before the first state reply, nothing to stamp');
});
