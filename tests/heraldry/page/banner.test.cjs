// The banner editor (banner.js, DHR-27): its geometry helpers, and its tables against the real C++
// (dovahheraldry-relay): every art and background the page offers is one the DLL accepts, every label is a catalogue
// key, and what the page makes (new layers, mirrored copies, custom colours) survives the DLL's checks unchanged.
//   node --test tests/page/banner.test.cjs   (the relay tests need it built: xmake build dovahheraldry-relay)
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

function loadBanner() {
  const sandbox = { setTimeout: () => 0 };
  sandbox.globalThis = sandbox;
  vm.createContext(sandbox);
  vm.runInContext(fs.readFileSync(path.join(PAGE, 'banner.js'), 'utf8'), sandbox);
  return sandbox.DovahHeraldryBanner;
}

function catalogueKeys() {
  return new Set(fs.readFileSync(path.join(ROOT, 'tools/localization/catalog.txt'), 'utf8').split(/\r?\n/)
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

const plain = (o) => JSON.parse(JSON.stringify(o));
const skip = !fs.existsSync(RELAY) && 'the relay is not built';

test('snapping, the selection box and mirrored copies', () => {
  const B = loadBanner();
  assert.deepEqual(plain(B.snapPlace(101.7, 118.4, true)), [100, 120]);
  assert.deepEqual(plain(B.snapPlace(101.7, 118.4, false)), [101.5, 118.5]);
  assert.deepEqual(plain(B.snapPlace(90.26, 140, true)), [90.5, 140]);
  assert.equal(B.snapTurn(52, true), 45);
  assert.equal(B.snapTurn(-20, true), 345);
  assert.equal(B.snapTurn(-20, false), 340);
  assert.equal(B.snapTurn(359, true), 0);
  assert.deepEqual(plain(B.layerBox({ art: 'dragon', x: 100, y: 120, size: 60 })), { x: 70, y: 90, w: 60, h: 60 });
  assert.deepEqual(plain(B.layerBox({ art: 'shape:stripe', x: 100, y: 120, size: 20, h: 200 })), { x: 90, y: 20, w: 20, h: 200 });
  assert.deepEqual(plain(B.layerBox({ art: 'shape:star', x: 100, y: 120, size: 20, h: 200 })), { x: 90, y: 110, w: 20, h: 20 });
  const m = B.mirrored({ art: 'wolfRampant', x: 34, y: 150, size: 54, turn: 30, mirror: false, colour: 'or' });
  assert.equal(m.x, 166);
  assert.equal(m.turn, 330);
  assert.equal(m.mirror, true);
  assert.equal(B.mirrored(m).x, 34);
});

test('custom colours stop at eight and are shared, not repeated', () => {
  const B = loadBanner();
  const b = { colours: [] };
  for (let i = 0; i < 8; i++) assert.equal(B.addColour(b, '#00000' + i), i);
  assert.equal(B.addColour(b, '#000003'), 3);
  assert.equal(B.addColour(b, '#ffffff'), null);
  assert.equal(b.colours.length, 8);
});

test('every art, background and label the editor offers is one the DLL takes, and translated', { skip }, async () => {
  const B = loadBanner();
  const keys = catalogueKeys();
  const r = relay();
  try {
    for (const [, label] of B.ARTS.concat(B.BACKGROUNDS)) assert.ok(keys.has(label), `${label} is not in the catalogue`);
    const field = { division: 'plain', tinctures: ['azure'] };
    // every art as a new layer, and its mirrored copy, back unchanged from the DLL
    const layers = B.ARTS.map(([art]) => B.newLayer({ field }, art));
    // sixteen at a time, so each banner (with the mirrored copies) stays within 32 layers
    for (let at = 0; at < layers.length; at += 16) {
      const chunk = layers.slice(at, at + 16);
      const b = { shape: 'banner', field, colours: [], layers: chunk.concat(chunk.map(B.mirrored)) };
      const reply = await r.ask('banner-set', { banner: b });
      assert.ok(!reply.error, reply.error);
      assert.equal(reply.banner.layers.length, b.layers.length);
      reply.banner.layers.forEach((l, i) => {
        const want = b.layers[i];
        assert.equal(l.art, want.art);
        assert.equal(l.x, want.x);
        assert.equal(l.mirror, want.mirror);
        assert.equal(l.turn, want.turn);
        assert.equal(l.colour, want.colour);
      });
    }
    // every background, and the 33rd layer refused
    for (const [shape] of B.BACKGROUNDS) assert.ok(!(await r.ask('banner-set', { banner: { shape, field, layers: [] } })).error, shape);
    const tooMany = Array.from({ length: B.MAX_LAYERS + 1 }, () => B.newLayer({ field }, 'sun'));
    assert.equal((await r.ask('banner-set', { banner: { field, layers: tooMany } })).error, 'banner');
    // a custom colour by index, as the page sends it
    const custom = await r.ask('banner-set', { banner: { field, colours: ['#7a4a22'], layers: [Object.assign(B.newLayer({ field }, 'dragon'), { colour: 0 })] } });
    assert.deepEqual(plain(custom.banner.colours), ['#7a4a22']);
    assert.equal(custom.banner.layers[0].colour, 0);
    assert.ok(custom.svg.includes('#7a4a22'));
    // the drawing names each layer's group, which the page moves while dragging
    assert.ok(custom.svg.includes('<g id="dhr-ban-l0" transform="translate(100 120)">'));
  } finally {
    r.close();
  }
});

test('every line and fur the editor offers for the field and the layers is one the DLL takes, and translated (DHR-33, DHR-39)', { skip }, async () => {
  const B = loadBanner();
  const keys = catalogueKeys();
  const r = relay();
  try {
    for (const [, label] of B.LINES.concat(B.FURS)) assert.ok(keys.has(label), `${label} is not in the catalogue`);
    for (const division of B.TAKES_LINE)
      for (const [line] of B.LINES)
        for (const [fur] of B.FURS) {
          const banner = { shape: 'flag', field: { division, line, tinctures: [fur, 'gules'] }, layers: [] };
          const reply = await r.ask('banner-set', { banner });
          assert.ok(!reply.error, `${division} ${line} ${fur}: ${reply.error}`);
          assert.equal(reply.banner.field.line || 'straight', line);
          assert.equal(reply.banner.field.tinctures[0], fur);
        }
    // since DHR-39 a fur is a layer's colour too, and a stripe or chevron takes every line the editor offers
    for (const [fur] of B.FURS) {
      const one = await r.ask('banner-set', { banner: { field: { division: 'plain', tinctures: ['azure'] }, layers: [Object.assign(B.newLayer({ field: { tinctures: ['azure'] } }, 'sun'), { colour: fur })] } });
      assert.ok(!one.error, `a ${fur} layer: ${one.error}`);
      assert.equal(one.banner.layers[0].colour, fur);
    }
    // a layer offers the first eight lines (its share code keeps three bits for one); a later line on a layer comes back
    // straight (DHR-17's raguly and dovetailed are for fields and the arms)
    for (const art of B.LAYER_LINES)
      for (const [line] of B.LINES) {
        const layer = Object.assign(B.newLayer({ field: { tinctures: ['azure'] } }, art), { line });
        const one = await r.ask('banner-set', { banner: { field: { division: 'plain', tinctures: ['azure'] }, layers: [layer] } });
        assert.ok(!one.error, `${art} ${line}: ${one.error}`);
        const layerLine = B.LINES.findIndex(([id]) => id === line) < 8 ? line : 'straight';
        assert.equal(one.banner.layers[0].line || 'straight', layerLine);
      }
  } finally {
    r.close();
  }
});

test('the editor page fits DovahHub: its files and the page as one script', () => {
  // DovahHub sends a module's files to the page as one script: 1 MiB per file, 4 MiB in all
  const files = fs.readdirSync(PAGE).map((f) => fs.statSync(path.join(PAGE, f)).size);
  for (const size of files) assert.ok(size < 1024 * 1024);
  assert.ok(files.reduce((a, b) => a + b, 0) < 4 * 1024 * 1024);
});

// DHR-92: a layer from "Start from my arms" is named by its words, whatever charge the arms bear
test("every charge of the arms has a name in the banner's layer list", () => {
  const B = loadBanner();
  const keys = catalogueKeys();
  const herald = fs.readFileSync(path.join(ROOT, 'Data/PrismaUI/views/DovahHub/modules/heraldry/herald.js'), 'utf8');
  const list = herald.slice(herald.indexOf('const CHARGES = ['), herald.indexOf(']];', herald.indexOf('const CHARGES = [')) + 3);
  const ids = [...list.matchAll(/\['(\w+)', /g)].map((m) => m[1]);
  assert.ok(ids.length >= 28 && ids.includes('cogwheel'), "the Herald tab's charges");
  for (const id of ids) assert.notEqual(B.artLabel(id), id, `${id} shows its raw id`);
  for (const [, label] of B.FROM_ARMS) assert.ok(keys.has(label), `${label} is not in the catalogue`);
  assert.ok(!B.ARTS.some(([art]) => B.FROM_ARMS.some(([id]) => id === art)), 'not offered in the art picker');
});
