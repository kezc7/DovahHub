// The generator in Node: every combination draws a clean SVG, rolls follow the rule of tincture and keep their locks,
// seeded arms follow the character, share codes round-trip, and the blazon reads as heraldry.
//   node --test tests/page/generator.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const load = require('../../../tools/heraldry/gallery/load.cjs');

const H = load();

// Well-formed, self-contained, and no text: a tag stack, and no element or attribute that could show words or reach out.
function checkSvg(svg, label) {
  assert.ok(svg.startsWith('<svg xmlns="http://www.w3.org/2000/svg"'), `${label}: not an SVG document`);
  const stack = [];
  for (const m of svg.matchAll(/<(\/?)([a-zA-Z]+)[^>]*?(\/?)>/g)) {
    const [, close, name, self] = m;
    if (close) assert.equal(stack.pop(), name, `${label}: </${name}> closes the wrong element`);
    else if (!self) stack.push(name);
  }
  assert.equal(stack.length, 0, `${label}: unclosed ${stack.join(', ')}`);
  assert.doesNotMatch(svg, /<(text|tspan|textPath|script|foreignObject|image|use|a|style)\b/i, `${label}: forbidden element`);
  assert.doesNotMatch(svg, /\b(href|on[a-z]+)\s*=/i, `${label}: forbidden attribute`);
  for (const m of svg.matchAll(/url\(([^)]*)\)/g)) assert.match(m[1], /^#[A-Za-z0-9_-]+$/, `${label}: url() must point inside the document`);
  assert.doesNotMatch(svg, /NaN|undefined|null/, `${label}: a bad number or value`);
}

const base = (o) => Object.assign(H.blank(), o);

test('every shape, division, ordinary and charge draws a clean SVG', () => {
  for (const shape of H.SHAPES)
    for (const field of H.DIVISIONS)
      for (const ordinary of H.ORDINARIES) {
        const arms = base({
          shape, field, ordinary,
          tinctures: field === 'plain' ? ['azure'] : ['azure', 'or'],
          ordinaryTincture: ordinary === 'none' ? null : 'argent',
          charge: 'wolf', chargeTincture: 'argent', counterchanged: false,
        });
        checkSvg(H.render(arms), `${shape}/${field}/${ordinary}`);
        if (field !== 'plain') checkSvg(H.render(Object.assign({}, arms, { counterchanged: true, chargeTincture: null })), `${shape}/${field}/${ordinary} counterchanged`);
      }
  for (const charge of H.CHARGES.slice(1)) {
    assert.ok(H.CHARGE_ART[charge], `${charge} has no drawing`);
    for (const t of H.TINCTURES) checkSvg(H.render(base({ tinctures: [H.isMetal(t) ? 'gules' : 'or'], charge, chargeTincture: t })), `${charge} ${t}`);
  }
});

test('every charge spot lies inside its shield', () => {
  for (const shape of H.SHAPES)
    for (const ordinary of H.ORDINARIES)
      for (const [cx, cy, s] of H.chargeSpots(ordinary, shape)) {
        assert.ok(s > 20, `${shape}/${ordinary}: a charge shrank to ${s.toFixed(1)}`);
        for (const [dx, dy] of [[-1, -1], [1, -1], [-1, 1], [1, 1]])
          assert.ok(H.insideShield(shape, cx + dx * s * 0.43, cy + dy * s * 0.43), `${shape}/${ordinary}: a charge at ${cx.toFixed(0)},${cy.toFixed(0)} crosses the edge`);
      }
});

test('two shields on one page never share an id', () => {
  const a = H.render(base({ field: 'perPale', tinctures: ['or', 'azure'], charge: 'sun', counterchanged: true }), { id: 'a' });
  const b = H.render(base({ field: 'perPale', tinctures: ['or', 'azure'], charge: 'sun', counterchanged: true }));
  const c = H.render(base({ field: 'perPale', tinctures: ['or', 'azure'], charge: 'sun', counterchanged: true }));
  const ids = (svg) => [...svg.matchAll(/id="([^"]+)"/g)].map((m) => m[1]);
  const all = [...ids(a), ...ids(b), ...ids(c)];
  assert.equal(new Set(all).size, all.length);
});

test('10,000 rolls all follow the rule of tincture', () => {
  const rand = H.rng('rule');
  const seen = { shape: new Set(), field: new Set(), ordinary: new Set(), charge: new Set() };
  for (let i = 0; i < 10000; i++) {
    const a = H.roll(rand);
    assert.deepEqual(H.problems(a), [], JSON.stringify(a));
    for (const k of Object.keys(seen)) seen[k].add(a[k]);
  }
  assert.equal(seen.shape.size, H.SHAPES.length);
  assert.equal(seen.field.size, H.DIVISIONS.length);
  assert.equal(seen.ordinary.size, H.ORDINARIES.length);
  assert.equal(seen.charge.size, H.CHARGES.length);
});

test('the rule of tincture catches each kind of break', () => {
  const ok = base({ tinctures: ['azure'], charge: 'wolf', chargeTincture: 'argent' });
  assert.deepEqual(H.problems(ok), []);
  assert.deepEqual(H.problems(base({ tinctures: ['azure'], charge: 'wolf', chargeTincture: 'gules' })), ['charge-on-field']);
  assert.deepEqual(H.problems(base({ field: 'perPale', tinctures: ['or', 'argent'] })), ['field-same-class']);
  assert.deepEqual(H.problems(base({ tinctures: ['or'], ordinary: 'fess', ordinaryTincture: 'argent' })), ['ordinary-on-field']);
  assert.deepEqual(H.problems(base({ field: 'perPale', tinctures: ['or', 'azure'], ordinary: 'fess', ordinaryTincture: 'azure' })), ['ordinary-on-field']);
  assert.deepEqual(H.problems(base({ tinctures: ['or'], charge: 'sun', counterchanged: true })), ['counterchanged-on-plain']);
  assert.deepEqual(H.problems(base({ field: 'perFess', tinctures: ['or', 'azure'], charge: 'sun', counterchanged: true })), []);
});

test('locked parts survive a roll', () => {
  const rand = H.rng('locks');
  const start = base({ shape: 'round', field: 'perBend', tinctures: ['sable', 'or'], ordinary: 'bordure', ordinaryTincture: 'gules', charge: 'wolf', chargeTincture: 'argent' });
  for (let i = 0; i < 500; i++) {
    const a = H.roll(rand, start, { shape: true, charge: true });
    assert.equal(a.shape, 'round');
    assert.equal(a.charge, 'wolf');
    assert.equal(a.chargeTincture, 'argent');
    assert.deepEqual(H.problems(a), [], JSON.stringify(a));
    const b = H.roll(rand, start, { field: true, tinctures: true, ordinary: true });
    assert.equal(b.field, 'perBend');
    assert.deepEqual(b.tinctures, ['sable', 'or']);
    assert.equal(b.ordinary, 'bordure');
    assert.equal(b.ordinaryTincture, 'gules');
    assert.deepEqual(H.problems(b), [], JSON.stringify(b));
  }
});

test('locks that break the rule are kept, and problems() says so', () => {
  const start = base({ tinctures: ['or'], charge: 'sun', chargeTincture: 'argent' });
  const a = H.roll(H.rng('bad'), start, { field: true, tinctures: true, charge: true });
  assert.equal(a.chargeTincture, 'argent');
  assert.deepEqual(a.tinctures, ['or']);
  assert.ok(H.problems(a).includes('charge-on-field'));
});

test('seeded arms follow the character, and the same character always gets the same arms', () => {
  const who = { name: 'Ysolda', race: 'Skyrim.esm|0x13746', stone: 'warrior', seed: 'save1' };
  assert.deepEqual(H.seeded(who), H.seeded(Object.assign({}, who)));
  assert.notDeepEqual(H.seeded(who), H.seeded(Object.assign({}, who, { seed: 'save2' })));
  let nordColours = 0;
  for (let i = 0; i < 200; i++) {
    const a = H.seeded({ name: 'N' + i, race: 'nord', stone: 'steed', seed: 's' });
    assert.equal(a.charge, 'horse');
    assert.deepEqual(H.problems(a), []);
    if (a.tinctures.includes('azure') || a.tinctures.includes('argent')) nordColours++;
  }
  assert.ok(nordColours > 140, `Nords lean blue and silver: ${nordColours} of 200`);
  for (const [stone, family] of Object.entries(H.STONE_CHARGES)) {
    const a = H.seeded({ name: 'Test', race: 'breton', stone, seed: 'x' });
    assert.ok(family.includes(a.charge), `${stone} gave ${a.charge}`);
  }
  // an unknown race or stone still gives good arms with a charge
  const odd = H.seeded({ name: 'Odd', race: 'MyRaces.esp|0x800', stone: 'MyStones.esp|0x801' });
  assert.notEqual(odd.charge, 'none');
  assert.deepEqual(H.problems(odd), []);
});

test('share codes round-trip and reject damage', () => {
  const rand = H.rng('codes');
  for (let i = 0; i < 5000; i++) {
    const a = H.roll(rand);
    const code = H.encode(a);
    assert.match(code, /^DH1-[A-Za-z0-9_-]{14}$/);
    assert.deepEqual(H.decode(code), a);
    assert.deepEqual(H.decode('  ' + code.toLowerCase().replace(/^dh1-/, 'dh1-').slice(0, 4) + code.slice(4) + ' '), a);
  }
  const code = H.encode(base({ tinctures: ['azure'], charge: 'dragon', chargeTincture: 'or' }));
  const flipped = code.slice(0, 8) + (code[8] === 'A' ? 'B' : 'A') + code.slice(9);
  assert.equal(H.decode(flipped), null);
  assert.equal(H.decode(code.slice(0, -1)), null);
  assert.equal(H.decode('DH1-!!!!!!!!!!!!!!'), null);
  assert.equal(H.decode(''), null);
});

test('blazon', () => {
  assert.equal(H.blazon(base({ tinctures: ['azure'], charge: 'dragon', chargeTincture: 'or', ordinary: 'bordure', ordinaryTincture: 'argent' })),
    'Azure, a dragon displayed Or, a bordure argent');
  assert.equal(H.blazon(base({ field: 'perBendSinister', tinctures: ['sable', 'or'], charge: 'wolf', counterchanged: true })),
    "Per bend sinister sable and Or, a wolf's head erased counterchanged");
  assert.equal(H.blazon(base({ tinctures: ['gules'], ordinary: 'chevron', ordinaryTincture: 'or', charge: 'tower', chargeTincture: 'argent' })),
    'Gules, a chevron Or between three towers argent');
  assert.equal(H.blazon(base({ tinctures: ['or'], ordinary: 'cross', ordinaryTincture: 'sable' })), 'Or, a cross sable');
  assert.equal(H.blazon(base({ tinctures: ['vert'], ordinary: 'chief', ordinaryTincture: 'argent', charge: 'axe', chargeTincture: 'or' })),
    'Vert, an axe Or, a chief argent');
  assert.equal(H.blazon(base({ field: 'paly', tinctures: ['argent', 'azure'] })), 'Paly of six argent and azure');
  // every charge and ordinary has words
  for (const c of H.CHARGES.slice(1)) assert.ok(H.BLAZON.en.charges[c], c);
  for (const o of H.ORDINARIES.slice(1)) assert.ok(H.BLAZON.en.ordinaries[o], o);
});
