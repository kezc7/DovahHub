// DHR-71: a hidden Herald tab never keeps the controller. Since DovahHub 0.99.14 (DHUB-139) a tab hears tabHidden when
// DovahHub closes on it or another tab is chosen, and tabShown only while DovahHub is on screen. Every place on the page
// that takes the controller for itself (the Custom grid, the banner's stage and its picker, placing the charges) gives
// it back on tabHidden, as B would, so DovahHub never opens with the stick driving a panel that isn't showing. The page
// sets itself up when its files load, not on tabShown. Runs without the relay or a browser: it reads the page's source.
//   node --test tests/page/tab-hidden.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const PAGE = path.join(path.resolve(__dirname, '../..'), 'Data/PrismaUI/views/DovahHub/modules/heraldry');
const herald = fs.readFileSync(path.join(PAGE, 'herald.js'), 'utf8').replace(/\r\n/g, '\n');
const banner = fs.readFileSync(path.join(PAGE, 'banner.js'), 'utf8').replace(/\r\n/g, '\n');

// the body of the page's one onEvent handler
function handler() {
  const at = herald.indexOf('mod.onEvent((name) => {');
  assert.ok(at > 0, 'herald.js registers an onEvent handler');
  const end = herald.indexOf('\n    });', at);
  assert.ok(end > at);
  return herald.slice(at, end);
}

// the body of `if (name === 'tabHidden') { ... }`
function hidden() {
  const body = handler();
  const at = body.indexOf("if (name === 'tabHidden') {");
  assert.ok(at > 0, 'the handler answers tabHidden');
  return body.slice(at, body.indexOf('\n      }', at));
}

test('every pad the page attaches is one tabHidden lets go of', () => {
  // the page's own attachNavigation calls, each kept in a variable the tabHidden branch releases
  const attached = [...herald.matchAll(/(state\.paintPad|placing\.pad)\s*=\s*input\.attachNavigation/g)].map((m) => m[1]);
  // DHR-87: the Custom grid and "Draw a charge" share state.paintPad (only one of them is drawn at a time)
  assert.deepEqual(attached.sort(), ['placing.pad', 'state.paintPad', 'state.paintPad']);
  const branch = hidden();
  assert.match(branch, /leavePaintPad\(\);/, 'the Custom grid gives the controller back');
  assert.match(branch, /if \(placing\.pad\) leavePlacing\(\);/, 'placing the charges ends, keeping where they were put');
  assert.match(branch, /if \(banner\) banner\.leave\(\);/, "the banner editor's pads are let go");
});

test("the banner editor's leave() lets go of both its pads", () => {
  const attached = [...banner.matchAll(/(ed\.pad|ed\.pickPad)\s*=\s*input\.attachNavigation/g)].map((m) => m[1]);
  assert.deepEqual(attached.sort(), ['ed.pad', 'ed.pickPad']);
  assert.match(banner, /leave\(\) \{ if \(ed\.pad\) leavePad\(\); closePicker\(\); \}/);
  assert.match(banner, /function leavePad\(\) \{[^}]*if \(ed\.pad\) \{ ed\.pad\(\); ed\.pad = null; \}/);
  assert.match(banner, /function closePicker\(\) \{[^}]*if \(ed\.pickPad\) \{ ed\.pickPad\(\); ed\.pickPad = null; \}/);
});

test('the page sets itself up when its files load, not only on tabShown', () => {
  const body = handler();
  assert.match(body, /if \(name === 'tabShown'\) \{ applyWords\(\); loadParty\(\)\.then\(load\); \}/);
  // after the handler, start() itself draws the page and asks for the state
  const after = herald.slice(herald.indexOf('mod.onEvent((name) => {'));
  assert.match(after, /\n    \}\);\n    wirePlacing\(\);\n    wireBlazon\(\);\n    applyWords\(\);\n    loadParty\(\)\.then\(load\);\n  \}/);
});

// DHR-87: "Draw a charge" on a controller, and the pads let go of as the view changes
test('"Draw a charge" takes the controller on A and draws with it', () => {
  const vm = require('node:vm');
  const sandbox = { setTimeout: () => 0 };
  sandbox.globalThis = sandbox;
  vm.createContext(sandbox);
  vm.runInContext(fs.readFileSync(path.join(PAGE, 'herald.js'), 'utf8'), sandbox);
  // DHR-97: the Custom grid's moves on a two-colour draft
  const { drawDraft, paintAction } = sandbox.DovahHeraldryPage;
  const draft = drawDraft(new Array(32 * 32).fill(false), 32);
  const move = (action, phase = 'press') => paintAction(draft, { action, phase });
  assert.equal(move('right'), 'cursor');
  assert.equal(draft.cursor, 1);
  draft.cursor = 0;
  move('up');
  assert.equal(draft.cursor, 0, 'held at the edge');
  draft.cursor = 5;
  move('down', 'repeat');
  assert.equal(draft.cursor, 37);
  assert.equal(move('down', 'release'), false);
  draft.cursor = 5;
  assert.equal(move('accept'), 'cell');
  assert.equal(draft.cells[5], 1, 'A fills an empty cell');
  assert.equal(paintAction(draft, { action: 'accept' }), 'cell');
  assert.equal(draft.cells[5], 0, 'A turns a filled cell off');
  assert.equal(move('tertiary'), 'cells');
  assert.equal(draft.cells[5], 1, 'Y undoes');
  assert.equal(move('secondary'), 'cell');
  assert.equal(draft.cells[5], 0, 'X clears');
  assert.equal(move('nextTab'), false, 'no colours to change: LB and RB are left to DovahHub');
  assert.equal(move('back'), false, 'B is left to the pad, which gives the controller back');
  const editor = herald.slice(herald.indexOf('function drawEditor('), herald.indexOf('async function useDrawing('));
  assert.match(editor, /state\.paintPad = input\.attachNavigation\(\{ root: board[\s\S]+onBack: \(\) => \{ leavePaintPad\(\); board\.focus\(\); return true; \}/);
  assert.match(editor, /board\.addEventListener\('click', \(event\) => \{ if \(event\.detail === 0\) enterPad\(\); \}\);/);
});

test('leaving the heraldic view, closing the picker or clicking a layer never strands the controller', () => {
  const show = herald.slice(herald.indexOf('function showMode(mode)'), herald.indexOf('async function switchMode('));
  assert.match(show, /if \(mode !== 'heraldic'\) \{\s+leavePaintPad\(\);\s+if \(placing\.pad\) leavePlacing\(\);\s+\}/);
  assert.match(banner, /function closePicker\(\) \{\s+\+\+ed\.grid;/, 'a late picker reply is dropped');
  assert.match(banner, /b\.addEventListener\('click', \(event\) => \{ ed\.sel = i; drawAll\(\); if \(event\.detail === 0\) enterPad\(\); \}\);/);
});

// DHR-97: the mirror and the fill, on both grids
test('the mirror paints a cell\'s twin, and the fill floods what touches', () => {
  const vm = require('node:vm');
  const sandbox = { setTimeout: () => 0 };
  sandbox.globalThis = sandbox;
  vm.createContext(sandbox);
  vm.runInContext(fs.readFileSync(path.join(PAGE, 'herald.js'), 'utf8'), sandbox);
  const { drawDraft, paintDraft, paintAction, gridTwin, gridFlood } = sandbox.DovahHeraldryPage;
  assert.equal(gridTwin(32, 0), 31);
  assert.equal(gridTwin(32, 32 + 5), 32 + 26);
  assert.equal(gridTwin(4, 1), 2);
  const draft = drawDraft(new Array(32 * 32).fill(false), 32);
  draft.mirror = true;
  draft.cursor = 3;
  assert.equal(paintAction(draft, { action: 'accept', phase: 'press' }), 'cells', 'two cells changed');
  assert.deepEqual([draft.cells[3], draft.cells[28]], [1, 1]);
  assert.equal(paintAction(draft, { action: 'tertiary', phase: 'press' }), 'cells');
  assert.deepEqual([draft.cells[3], draft.cells[28]], [0, 0], 'one undo takes both back');
  // a ring of drawn cells round (1..2, 1..2) on a 4 x 4 grid: the fill inside stays inside
  const ring = drawDraft(new Array(16).fill(false), 4);
  for (const i of [0, 1, 2, 3, 4, 7, 8, 11, 12, 13, 14, 15]) ring.cells[i] = 1;
  ring.tool = 'fill';
  ring.cursor = 5;
  assert.equal(paintAction(ring, { action: 'accept', phase: 'press' }), 'cells');
  assert.deepEqual(Array.from(ring.cells), new Array(16).fill(1), 'the four inside are filled');
  assert.equal(paintAction(ring, { action: 'tertiary', phase: 'press' }), 'cells');
  assert.equal(ring.cells[5], 0, 'the fill is one stroke to undo');
  // corner to corner doesn't count
  const diag = drawDraft([true, false, false, true], 2);
  assert.deepEqual(Array.from(gridFlood(diag, 1, 1)).sort(), [1]);
  // the Custom grid: the brush's colour, flooded
  const paint = paintDraft({ shape: 'heater', field: { division: 'plain', tinctures: ['azure'] } }, 32);
  paint.tool = 'fill';
  paint.brush = 4;
  paint.cursor = 0;
  assert.equal(paintAction(paint, { action: 'accept', phase: 'press' }), 'cells');
  assert.ok(Array.from(paint.cells).every((c) => c === 4), 'an empty grid floods whole');
  assert.equal(paintAction(paint, { action: 'accept', phase: 'press' }), 'none', 'a fill of the same colour changes nothing');
  // the buttons are on since the player approved the mockup (22 Nov)
  assert.match(herald, /const GRID_TOOLS = true;/);
  assert.match(herald, /function gridTools\(parent, draft, key\) \{\s+if \(!GRID_TOOLS\) return;/);
  assert.match(herald, /gridTools\(wrap, draft, 'draw'\);/);
  assert.match(herald, /gridTools\(wrap, draft, 'paint'\);/);
});

// DHR-98: "How it wears", the pieces in order from the DLL's reply, on since the player approved the mockup
test('the "How it wears" strip shows the pieces the reply drew, in order', () => {
  const vm = require('node:vm');
  const sandbox = { setTimeout: () => 0 };
  sandbox.globalThis = sandbox;
  vm.createContext(sandbox);
  vm.runInContext(fs.readFileSync(path.join(PAGE, 'herald.js'), 'utf8'), sandbox);
  const { WEARS, wearsFigures } = sandbox.DovahHeraldryPage;
  assert.deepEqual(Array.from(WEARS, ([key]) => key), ['painted', 'cape', 'tabard', 'barding', 'cloth'], 'the keys the wears request sends');
  const reply = { painted: '<svg a/>', cape: '<svg b/>', tabard: '<svg c/>', barding: '<svg d/>', cloth: '<svg e/>' };
  assert.deepEqual(Array.from(wearsFigures(reply), (f) => f.key), ['painted', 'cape', 'tabard', 'barding', 'cloth']);
  assert.equal(wearsFigures(reply)[4].label, 'Banner');
  assert.deepEqual(Array.from(wearsFigures({ painted: '<svg a/>', cape: 7, tabard: 'nope' }), (f) => f.key), ['painted'], 'only drawings');
  assert.equal(wearsFigures({ error: 'arms' }).length, 0);
  assert.equal(wearsFigures(null).length, 0);
  assert.match(herald, /const WEARS_STRIP = true;/);
  assert.match(herald, /function drawWears\(\) \{\s+if \(!WEARS_STRIP\) return;/);
  assert.match(herald, /state\.svg = reply\.svg;\s+drawWears\(\);/);
  assert.match(herald, /if \(ticket !== wears\.ticket \|\| !wears\.open\) return;/, 'a late reply for older arms is dropped');
});

// DHR-100: who wears what of ours, from the party reply, and the house livery's choice off until the player has seen it
test('the party summary lists who wears what, in order, and marks the house livery', () => {
  const vm = require('node:vm');
  const sandbox = { setTimeout: () => 0 };
  sandbox.globalThis = sandbox;
  vm.createContext(sandbox);
  vm.runInContext(fs.readFileSync(path.join(PAGE, 'herald.js'), 'utf8'), sandbox);
  const { LIVERIES, wearingSummary } = sandbox.DovahHeraldryPage;
  assert.deepEqual(Array.from(LIVERIES, ([id]) => id), ['none', 'bordure', 'label', 'crescent', 'mullet'], 'the difference names the livery request takes');
  const party = [
    { key: 'player', self: true, name: 'Ysolda', wears: ['cape', 'shield'] },
    { key: 'A', name: 'Lydia', livery: true, wears: ['tabard', 'barding'] },
    { key: 'B', name: 'Faendal', wears: [] },
    { key: 'C', name: 'Marcurio' },
  ];
  const s = wearingSummary(party);
  assert.equal(s.length, 2, 'only those wearing something');
  assert.deepEqual(Array.from(s[0].pieces), ['Shield', 'Cape'], 'in the pieces\' order, not the reply\'s');
  assert.equal(s[0].self, true);
  assert.equal(s[1].livery, true);
  assert.deepEqual(Array.from(s[1].pieces), ['Tabard', 'Barding']);
  assert.equal(wearingSummary(null).length, 0);
  assert.match(herald, /const LIVERY_UI = true;/);  // approved, 23 Nov
  assert.match(herald, /function drawLivery\(\) \{\s+if \(!LIVERY_UI\) return;/);
});

// DHR-99: the quartering layer: the arms alone, then quarterly with the spouse's and each saved design
test('quartering offers the arms alone, the spouse\'s and each saved design, and only for the player', () => {
  const vm = require('node:vm');
  const sandbox = { setTimeout: () => 0 };
  sandbox.globalThis = sandbox;
  vm.createContext(sandbox);
  vm.runInContext(fs.readFileSync(path.join(PAGE, 'herald.js'), 'utf8'), sandbox);
  const { quarterOptions, setQuarterCoats, LAYERS } = sandbox.DovahHeraldryPage;
  const mine = { v: 1, shape: 'heater', field: { division: 'plain', tinctures: ['azure'] }, marshal: { kind: 'quarterlyCopy', arms: { v: 1 } } };
  const theirs = { v: 1, shape: 'heater', field: { division: 'plain', tinctures: ['gules'] } };
  setQuarterCoats({ spouse: { key: 'S', name: 'Ysolda', arms: theirs }, designs: [{ name: 'Old house', arms: theirs }] });
  const options = quarterOptions(mine);
  assert.deepEqual(Array.from(options, ([label]) => label), ['Your arms alone', "Quarterly with your spouse's", 'Old house']);
  assert.equal(options[0][1].marshal, undefined, 'alone: no marshal');
  assert.equal(options[1][1].marshal.kind, 'quarterlySpouse');
  assert.equal(options[2][1].marshal.kind, 'quarterlyCopy');
  assert.equal(options[2][1].field.tinctures[0], 'azure', 'the arms themselves are kept');
  setQuarterCoats({ spouse: null, designs: [] });
  assert.equal(quarterOptions(mine).length, 1);
  assert.ok(LAYERS.some((l) => l.id === 'quarter'));
  assert.match(herald, /quarterAllowed = state\.actor === 'player';/);
});
