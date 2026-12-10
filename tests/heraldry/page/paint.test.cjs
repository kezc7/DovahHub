// DHR-69: the Custom editor, the whole shield painted on a 32 x 32 grid. Its grid code (the cells as Drawn.h packs them,
// the cursor, painting, erasing, undo and the brush, from the controller and the keyboard) runs here without DovahHub;
// with the relay built, painted arms go through the real C++ and come back as they were saved.
//   node --test tests/page/paint.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');
const { spawn } = require('node:child_process');
const readline = require('node:readline');

const ROOT = path.resolve(__dirname, '../..');
const PAGE = path.join(ROOT, 'Data/PrismaUI/views/DovahHub/modules/heraldry');
const RELAY = path.join(ROOT, 'build/windows/x64/release/dovahheraldry-relay.exe');
const SIDE = 32;

function loadPage() {
  const sandbox = { setTimeout: () => 0 };
  sandbox.globalThis = sandbox;
  vm.createContext(sandbox);
  vm.runInContext(fs.readFileSync(path.join(PAGE, 'locales.js'), 'utf8'), sandbox);
  vm.runInContext(fs.readFileSync(path.join(PAGE, 'herald.js'), 'utf8'), sandbox);
  return sandbox.DovahHeraldryPage;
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

const PLAIN = { v: 1, shape: 'heater', field: { division: 'plain', tinctures: ['azure'] } };
const press = (action) => ({ action, phase: 'press' });

test('the grid packs as Drawn.h does: eight cells to a little-endian 24-bit word, and back', () => {
  const page = loadPage();
  const cells = new Uint8Array(SIDE * SIDE);
  assert.equal(page.paintHex(cells), '00'.repeat(384));
  cells[0] = 7;
  cells[1] = 1;
  cells[8] = 3;
  cells[SIDE * SIDE - 1] = 5;
  const hex = page.paintHex(cells);
  assert.equal(hex.length, 768);
  assert.equal(hex.slice(0, 12), '0f0000030000');  // 7 | 1 << 3, then the next word's first cell
  assert.deepEqual(Array.from(page.paintCells(hex, SIDE)), Array.from(cells));
  assert.equal(page.paintCells('not hex', SIDE).every((c) => c === 0), true);
});

test('a draft starts from the arms: their paint, shape and background, a brush that shows on it, the cursor in the middle', () => {
  const page = loadPage();
  const cells = new Uint8Array(SIDE * SIDE);
  cells[10] = 6;
  const draft = page.paintDraft({ ...PLAIN, shape: 'round', paint: page.paintHex(cells) }, SIDE);
  assert.equal(draft.shape, 'round');
  assert.equal(draft.background, 3);  // azure
  assert.equal(draft.brush, 1);
  assert.equal(draft.cells[10], 6);
  assert.equal(draft.cursor, SIDE * SIDE / 2 + SIDE / 2);
  // on a gold field the first brush is silver, not gold on gold
  assert.equal(page.paintDraft({ ...PLAIN, field: { division: 'plain', tinctures: ['or'] } }, SIDE).brush, 2);
});

test('the controller moves the cursor, paints, erases, undoes and changes the brush', () => {
  const page = loadPage();
  const draft = page.paintDraft(PLAIN, SIDE);
  const start = draft.cursor;
  assert.equal(page.paintAction(draft, press('right')), 'cursor');
  assert.equal(draft.cursor, start + 1);
  assert.equal(page.paintAction(draft, { action: 'down', phase: 'repeat' }), 'cursor');
  assert.equal(draft.cursor, start + 1 + SIDE);
  assert.equal(page.paintAction(draft, { action: 'down', phase: 'release' }), false);
  // A paints with the brush, as a stroke of its own
  assert.equal(page.paintAction(draft, press('accept')), 'cell');
  assert.equal(draft.cells[draft.cursor], 1);
  assert.equal(draft.undo.length, 1);
  assert.equal(page.paintAction(draft, press('accept')), 'none');  // the same again changes nothing
  assert.equal(draft.undo.length, 1);
  // RB to red, paint the next cell; LB from the eraser wraps round to purple
  assert.equal(page.paintAction(draft, press('nextTab')), 'brush');
  assert.equal(page.paintAction(draft, press('nextTab')), 'brush');
  assert.equal(draft.brush, 3);
  page.paintAction(draft, press('left'));
  page.paintAction(draft, press('accept'));
  assert.equal(draft.cells[draft.cursor], 3);
  // X erases, Y undoes the erasing, then the red
  page.paintAction(draft, press('secondary'));
  assert.equal(draft.cells[draft.cursor], 0);
  assert.equal(page.paintAction(draft, press('tertiary')), 'cells');
  assert.equal(draft.cells[draft.cursor], 3);
  page.paintAction(draft, press('tertiary'));
  assert.equal(draft.cells[draft.cursor], 0);
  page.paintAction(draft, press('tertiary'));
  assert.equal(draft.cells.every((c) => c === 0), true);
  assert.equal(page.paintAction(draft, press('tertiary')), 'none');
  draft.brush = 0;
  assert.equal(page.paintAction(draft, press('previousTab')), 'brush');
  assert.equal(draft.brush, 7);
  // a held A paints once, and B is the page's (it gives the controller back)
  assert.equal(page.paintAction(draft, { action: 'accept', phase: 'repeat' }), false);
  assert.equal(page.paintAction(draft, press('back')), false);
});

test('the cursor stays on the grid at every edge', () => {
  const page = loadPage();
  const draft = page.paintDraft(PLAIN, SIDE);
  for (let i = 0; i < 40; ++i) page.paintAction(draft, press('up'));
  for (let i = 0; i < 40; ++i) page.paintAction(draft, press('left'));
  assert.equal(draft.cursor, 0);
  for (let i = 0; i < 40; ++i) page.paintAction(draft, press('down'));
  for (let i = 0; i < 40; ++i) page.paintAction(draft, press('right'));
  assert.equal(draft.cursor, SIDE * SIDE - 1);
});

test('undo keeps the last 40 strokes', () => {
  const page = loadPage();
  const draft = page.paintDraft(PLAIN, SIDE);
  for (let i = 0; i < 50; ++i) {
    draft.cursor = i;  // fifty different cells, a stroke each
    page.paintAction(draft, press('accept'));
  }
  assert.equal(draft.undo.length, 40);
});

test('the keyboard is the controller: arrows, Space and Enter, Delete and Backspace, Ctrl+Z, [ and ]', () => {
  const page = loadPage();
  const key = (k, extra = {}) => page.paintKey({ key: k, ...extra });
  assert.equal(key('ArrowUp').action, 'up');
  assert.equal(key(' ').action, 'accept');
  assert.equal(key('Enter').action, 'accept');
  assert.equal(key('Delete').action, 'secondary');
  assert.equal(key('Backspace').action, 'secondary');
  assert.equal(key('z', { ctrlKey: true }).action, 'tertiary');
  assert.equal(key('[').action, 'previousTab');
  assert.equal(key(']').action, 'nextTab');
  assert.equal(key(' ', { repeat: true }).phase, 'repeat');
  assert.equal(key('q'), null);
  assert.equal(key('z'), null);
});

test('the Custom part shows only on its own: no options, no lock, painted arms keep only it and what is round the shield', () => {
  const page = loadPage();
  const custom = page.LAYERS.find((l) => l.id === 'paint');
  assert.ok(custom);
  assert.equal(custom.lock, undefined);
  assert.equal(custom.options(PLAIN).length, 0);
});

test('painted arms go through the DLL and come back as they were saved', { skip: !fs.existsSync(RELAY) && 'the relay is not built' }, async () => {
  const page = loadPage();
  const draft = page.paintDraft(PLAIN, SIDE);
  // a stroke with the controller, and one cell in each colour
  for (let colour = 1; colour <= 7; ++colour) {
    draft.brush = colour;
    page.paintAction(draft, press('accept'));
    page.paintAction(draft, press('right'));
  }
  const paint = page.paintHex(draft.cells);
  const arms = { ...PLAIN, shape: 'kite', field: { division: 'plain', tinctures: ['vert'] }, paint };
  const r = relay();
  try {
    const editor = await r.ask('paint-editor', {});
    assert.equal(editor.side, SIDE);
    assert.equal(editor.colours.length, 7);
    for (const shape of ['heater', 'kite', 'round', 'imperial', 'banner']) {
      assert.ok(editor.shapes[shape] && editor.shapes[shape].path && editor.shapes[shape].box.length === 4, shape);
    }
    const set = await r.ask('set', { arms });
    assert.ok(!set.error, JSON.stringify(set));
    assert.equal(set.arms.paint, paint);
    assert.equal(set.arms.shape, 'kite');
    assert.match(set.blazon, /^Hand-drawn arms/);
    // read back from the store, as the page does after a load
    const state = await r.ask('state', {});
    assert.equal(state.arms.paint, paint);
    assert.deepEqual(Array.from(page.paintCells(state.arms.paint, SIDE)), Array.from(draft.cells));
    // the share code carries it whole
    const imported = await r.ask('import', { code: set.code });
    assert.equal(imported.kind, 'arms');
    assert.equal(imported.arms.paint, paint);
    // a roll leaves painted arms as they are
    const rolled = await r.ask('roll', { arms: set.arms, locks: {} });
    assert.equal(rolled.arms.paint, paint);
    // paint can't go with charges
    const mixed = await r.ask('set', { arms: { ...arms, charges: [{ id: 'wolf', tincture: 'or', count: 1 }] } });
    assert.ok(mixed.error, JSON.stringify(mixed));
  } finally {
    r.close();
  }
});
