// DovahHeraldry's reference generator: the page prototype the C++ core (src/core/heraldry) was ported from. It isn't
// shipped. Its drawings are the source of src/core/heraldry/Charges.inc (tools/charges/gen-charges.cjs), and its tests
// and gallery are kept as the expected look. Pure functions, no DOM; it runs in a browser and in the Node tests.
(function (root) {
  'use strict';
  const H = (root.DovahHeraldry = root.DovahHeraldry || {});

  // Bump when the drawing of the same choices changes, so the page redraws stored arms.
  H.GENERATOR = 1;
  H.FORMAT = 1;

  // ---- tables ------------------------------------------------------------------------------------------------------
  // Share codes store each part as its index in these lists, so they are append-only: never reorder or remove.
  H.SHAPES = ['heater', 'kite', 'round', 'imperial', 'banner'];
  H.DIVISIONS = ['plain', 'perPale', 'perFess', 'perBend', 'perBendSinister', 'quarterly', 'perChevron', 'gyronny', 'paly', 'barry', 'chequy'];
  H.ORDINARIES = ['none', 'chief', 'fess', 'pale', 'bend', 'chevron', 'cross', 'saltire', 'bordure'];
  H.TINCTURES = ['or', 'argent', 'gules', 'azure', 'vert', 'sable', 'purpure'];
  H.CHARGES = ['none', 'dragon', 'wolf', 'bear', 'horse', 'hawk', 'sabreCat', 'mammoth', 'tree', 'sword', 'axe', 'crown', 'moon', 'sun', 'tower', 'ship', 'anvil',
    'wolfRampant', 'bearRampant', 'horseRampant', 'sabreCatRampant', 'mammothRampant'];

  H.METALS = ['or', 'argent'];
  H.COLOURS = ['gules', 'azure', 'vert', 'sable', 'purpure'];
  H.isMetal = (t) => H.METALS.includes(t);
  H.tinctureClass = (t) => (H.isMetal(t) ? 'metal' : 'colour');

  // Fields made of many pieces: charges over them are hard to read, so rolls rarely put one there.
  const MULTI = ['gyronny', 'paly', 'barry', 'chequy'];
  H.isMultiPart = (division) => MULTI.includes(division);

  // How many charges an ordinary leaves room for, and where (draw.js places them). Phase 1 keeps every charge on the
  // field: alone, below a chief, inside a bordure, or "between" the pieces of the other ordinaries.
  H.CHARGE_COUNT = { none: 1, bordure: 1, chief: 1, fess: 3, pale: 2, bend: 2, chevron: 3, cross: 4, saltire: 4 };
  H.chargeCount = (arms) => (arms.charge === 'none' ? 0 : H.CHARGE_COUNT[arms.ordinary] || 1);

  H.blank = () => ({
    v: H.FORMAT,
    shape: 'heater',
    field: 'plain',
    tinctures: ['azure'],
    ordinary: 'none',
    ordinaryTincture: null,
    charge: 'none',
    chargeTincture: null,
    counterchanged: false,
  });

  H.clone = (arms) => JSON.parse(JSON.stringify(arms));

  // ---- the rule of tincture ----------------------------------------------------------------------------------------
  // Never metal on metal or colour on colour, so every shield reads at a glance:
  //   a divided field is one metal and one colour;
  //   an ordinary on a plain field is the other class; on a divided field it is neither of the field's tinctures
  //     (it lies across both, and the drawn outline separates it);
  //   a charge on a plain field is the other class; on a divided field it is counterchanged (it takes the other
  //     tincture on each side) or neither of the field's tinctures.
  // Returns a list of problems; empty means the arms follow the rule.
  H.problems = function (arms) {
    const out = [];
    if (!H.SHAPES.includes(arms.shape)) out.push('shape');
    if (!H.DIVISIONS.includes(arms.field)) out.push('field');
    const t = arms.tinctures || [];
    const plain = arms.field === 'plain';
    if (t.length !== (plain ? 1 : 2) || !t.every((x) => H.TINCTURES.includes(x))) {
      out.push('tinctures');
      return out;
    }
    if (!plain && H.tinctureClass(t[0]) === H.tinctureClass(t[1])) out.push('field-same-class');
    if (!H.ORDINARIES.includes(arms.ordinary)) out.push('ordinary');
    else if (arms.ordinary !== 'none') {
      const o = arms.ordinaryTincture;
      if (!H.TINCTURES.includes(o)) out.push('ordinary-tincture');
      else if (plain ? H.tinctureClass(o) === H.tinctureClass(t[0]) : t.includes(o)) out.push('ordinary-on-field');
    }
    if (!H.CHARGES.includes(arms.charge)) out.push('charge');
    else if (arms.charge !== 'none') {
      if (arms.counterchanged) {
        if (plain) out.push('counterchanged-on-plain');
      } else {
        const c = arms.chargeTincture;
        if (!H.TINCTURES.includes(c)) out.push('charge-tincture');
        else if (plain ? H.tinctureClass(c) === H.tinctureClass(t[0]) : t.includes(c)) out.push('charge-on-field');
      }
    }
    return out;
  };
  H.follows = (arms) => H.problems(arms).length === 0;

  // ---- random numbers ----------------------------------------------------------------------------------------------
  // FNV-1a to a 32-bit seed, then mulberry32: small, fast and the same in every browser.
  H.hash = function (text) {
    let h = 0x811c9dc5;
    const s = String(text);
    for (let i = 0; i < s.length; i++) {
      h ^= s.charCodeAt(i);
      h = Math.imul(h, 0x01000193) >>> 0;
    }
    return h >>> 0;
  };
  H.rng = function (seed) {
    let a = (typeof seed === 'number' ? seed : H.hash(seed)) >>> 0;
    const next = function () {
      a = (a + 0x6d2b79f5) >>> 0;
      let t = a;
      t = Math.imul(t ^ (t >>> 15), t | 1);
      t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
      return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
    };
    next.pick = (list) => list[Math.floor(next() * list.length)];
    // weights: {key: weight}
    next.weighted = function (weights) {
      const keys = Object.keys(weights).filter((k) => weights[k] > 0);
      let total = 0;
      for (const k of keys) total += weights[k];
      let r = next() * total;
      for (const k of keys) {
        r -= weights[k];
        if (r < 0) return k;
      }
      return keys[keys.length - 1];
    };
    return next;
  };

  // ---- rolling -------------------------------------------------------------------------------------------------------
  const SHAPE_WEIGHTS = { heater: 34, kite: 14, round: 20, imperial: 16, banner: 16 };
  const DIVISION_WEIGHTS = { plain: 30, perPale: 10, perFess: 8, perBend: 8, perBendSinister: 4, quarterly: 8, perChevron: 6, gyronny: 4, paly: 5, barry: 5, chequy: 4 };

  function ordinaryWeights(division) {
    if (division === 'plain') return { none: 26, chief: 12, fess: 10, pale: 7, bend: 10, chevron: 10, cross: 6, saltire: 5, bordure: 10 };
    if (H.isMultiPart(division)) return { none: 60, chief: 20, bordure: 20 };
    return { none: 40, chief: 12, fess: 4, pale: 3, bend: 4, chevron: 4, cross: 3, saltire: 2, bordure: 14 };
  }

  function chargeChance(arms) {
    if (H.isMultiPart(arms.field)) return 0.3;
    return ['none', 'bordure', 'chief'].includes(arms.ordinary) ? 0.85 : 0.55;
  }

  // A tincture of a class, leaning to the palette's choices (palette: {metals:[...], colours:[...]}, either optional).
  function tinctureOf(rand, cls, palette, avoid) {
    const all = cls === 'metal' ? H.METALS : H.COLOURS;
    const lean = ((palette && (cls === 'metal' ? palette.metals : palette.colours)) || []).filter((t) => all.includes(t) && !(avoid || []).includes(t));
    const pool = all.filter((t) => !(avoid || []).includes(t));
    if (lean.length && rand() < 0.75) return rand.pick(lean);
    return pool.length ? rand.pick(pool) : rand.pick(all);
  }

  function firstClass(rand, palette) {
    const lean = palette && palette.first;
    if (lean && rand() < 0.75) return lean;
    return rand() < 0.5 ? 'metal' : 'colour';
  }

  // One full draw of every unlocked part, given the locked ones. May break the rule; roll() retries.
  function draw(rand, base, locks, opts) {
    const a = H.clone(base);
    const palette = opts.palette;
    if (!locks.shape) a.shape = rand.weighted(SHAPE_WEIGHTS);
    if (!locks.field) a.field = rand.weighted(DIVISION_WEIGHTS);
    const plain = a.field === 'plain';

    if (!locks.tinctures) {
      const c1 = firstClass(rand, palette);
      const t1 = tinctureOf(rand, c1, palette);
      a.tinctures = plain ? [t1] : [t1, tinctureOf(rand, c1 === 'metal' ? 'colour' : 'metal', palette)];
    } else {
      // keep the locked tinctures, fitting their number to the division
      const t = (a.tinctures || []).slice(0, 2);
      if (plain) a.tinctures = [t[0]];
      else if (t.length < 2) a.tinctures = [t[0], tinctureOf(rand, H.isMetal(t[0]) ? 'colour' : 'metal', palette)];
    }

    if (!locks.ordinary) {
      a.ordinary = rand.weighted(ordinaryWeights(a.field));
      a.ordinaryTincture = null;
      if (a.ordinary !== 'none') {
        a.ordinaryTincture = plain
          ? tinctureOf(rand, H.isMetal(a.tinctures[0]) ? 'colour' : 'metal', palette)
          : rand.pick(H.TINCTURES.filter((t) => !a.tinctures.includes(t)));
      }
    }

    if (!locks.charge) {
      const family = opts.charges && opts.charges.length ? opts.charges : H.CHARGES.slice(1);
      const has = opts.alwaysCharge || rand() < chargeChance(a);
      a.charge = has ? rand.pick(family) : 'none';
      a.chargeTincture = null;
      a.counterchanged = false;
      if (has) {
        if (plain) a.chargeTincture = tinctureOf(rand, H.isMetal(a.tinctures[0]) ? 'colour' : 'metal', palette);
        else if (!H.isMultiPart(a.field) && rand() < 0.6) a.counterchanged = true;
        else a.chargeTincture = rand.pick(H.TINCTURES.filter((t) => !a.tinctures.includes(t)));
      }
    } else if (a.counterchanged && plain) {
      // a locked counterchanged charge on a field that became plain: the nearest reading is the other class
      a.counterchanged = false;
      a.chargeTincture = tinctureOf(rand, H.isMetal(a.tinctures[0]) ? 'colour' : 'metal', palette);
    }
    return a;
  }

  // Roll the unlocked parts. locks: {shape, field, tinctures, ordinary, charge} (true = keep as in base).
  // opts: {palette, charges (a charge family to choose from), alwaysCharge}. The result follows the rule of tincture
  // unless the locked parts themselves break it (then the last try is returned and problems() says why).
  H.roll = function (rand, base, locks, opts) {
    base = base || H.blank();
    locks = locks || {};
    opts = opts || {};
    let last = null;
    for (let i = 0; i < 400; i++) {
      last = draw(rand, base, locks, opts);
      if (H.follows(last)) return last;
    }
    return last;
  };

  // ---- seeded defaults ---------------------------------------------------------------------------------------------
  // The first arms come from the character: race leans the palette, the standing stone picks the charge family.
  // Keys are the game's own race and stone ids as the DLL reports them (FormKeys), plus short names for tests.
  // Race and stone tables follow docs/DESIGN.md §6 (weights, never fixed).
  H.RACE_PALETTES = {
    nord: { first: 'colour', colours: ['azure'], metals: ['argent'] },
    redguard: { first: 'metal', colours: ['gules'], metals: ['or'] },
    breton: { first: 'colour', colours: ['azure'], metals: ['or'] },
    imperial: { first: 'colour', colours: ['gules'], metals: ['or'] },
    altmer: { first: 'metal', colours: ['vert'], metals: ['or'] },
    bosmer: { first: 'colour', colours: ['vert'], metals: ['argent'] },
    dunmer: { first: 'colour', colours: ['sable', 'gules'], metals: [] },
    orc: { first: 'colour', colours: ['sable'], metals: ['argent'] },
    khajiit: { first: 'metal', colours: ['sable'], metals: ['or'] },
    argonian: { first: 'colour', colours: ['vert', 'sable'], metals: [] },
  };
  // The ten playable races in Skyrim.esm (and their vampire forms), by FormKey as the DLL sends them.
  H.RACE_KEYS = {
    'Skyrim.esm|0x13746': 'nord', 'Skyrim.esm|0x88794': 'nord',
    'Skyrim.esm|0x13744': 'imperial', 'Skyrim.esm|0x88844': 'imperial',
    'Skyrim.esm|0x13741': 'breton', 'Skyrim.esm|0x8883C': 'breton',
    'Skyrim.esm|0x13748': 'redguard', 'Skyrim.esm|0x88846': 'redguard',
    'Skyrim.esm|0x13743': 'altmer', 'Skyrim.esm|0x88840': 'altmer',
    'Skyrim.esm|0x13749': 'bosmer', 'Skyrim.esm|0x88884': 'bosmer',
    'Skyrim.esm|0x13742': 'dunmer', 'Skyrim.esm|0x8883D': 'dunmer',
    'Skyrim.esm|0x13747': 'orc', 'Skyrim.esm|0xA82B9': 'orc',
    'Skyrim.esm|0x13745': 'khajiit', 'Skyrim.esm|0x88845': 'khajiit',
    'Skyrim.esm|0x13740': 'argonian', 'Skyrim.esm|0x8883A': 'argonian',
  };
  // The dragon is earned (DESIGN.md §9), so no stone gives it.
  H.STONE_CHARGES = {
    warrior: ['sword', 'axe'],
    mage: ['sun'],
    thief: ['hawk'],
    lord: ['tower'],
    lady: ['tree'],
    steed: ['horse'],
    lover: ['moon'],
    atronach: ['anvil'],
    apprentice: ['ship'],
    ritual: ['bear'],
    serpent: ['sabreCat'],
    shadow: ['wolf'],
    tower: ['crown'],
  };
  // The standing stone abilities by FormKey. Filled in once checked against the game data (DESIGN.md, open items);
  // until then a stone is only known by its short name.
  H.STONE_KEYS = {};

  function resolve(table, keys, value) {
    if (!value) return null;
    if (table[value]) return value;
    return keys[value] || null;
  }

  // who: {name, race, stone, seed}. race and stone are short names or FormKeys; seed is anything that tells saves
  // apart (the DLL sends the save's id). Always gives a charge, from the stone's family when the stone is known.
  H.seeded = function (who) {
    who = who || {};
    const race = resolve(H.RACE_PALETTES, H.RACE_KEYS, who.race);
    const stone = resolve(H.STONE_CHARGES, H.STONE_KEYS, who.stone);
    const rand = H.rng([who.name || '', who.race || '', who.stone || '', who.seed || ''].join('|'));
    return H.roll(rand, H.blank(), {}, {
      palette: race ? H.RACE_PALETTES[race] : null,
      charges: stone ? H.STONE_CHARGES[stone] : null,
      alwaysCharge: true,
    });
  };

  // ---- share codes ---------------------------------------------------------------------------------------------------
  // "DH1-" and ten bytes in base64url: format, shape, division, two tinctures, ordinary and its tincture, charge and
  // its tincture (254 = counterchanged), and a check byte. 255 means "none".
  const NONE = 255;
  const COUNTER = 254;
  const B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';

  function b64encode(bytes) {
    let out = '';
    for (let i = 0; i < bytes.length; i += 3) {
      const n = (bytes[i] << 16) | ((bytes[i + 1] || 0) << 8) | (bytes[i + 2] || 0);
      const chars = i + 2 < bytes.length ? 4 : i + 1 < bytes.length ? 3 : 2;
      for (let c = 0; c < chars; c++) out += B64[(n >> (18 - 6 * c)) & 63];
    }
    return out;
  }
  function b64decode(text) {
    const bytes = [];
    for (let i = 0; i < text.length; i += 4) {
      const chunk = text.slice(i, i + 4);
      let n = 0;
      for (let c = 0; c < 4; c++) {
        const v = c < chunk.length ? B64.indexOf(chunk[c]) : 0;
        if (v < 0) return null;
        n |= v << (18 - 6 * c);
      }
      bytes.push((n >> 16) & 255);
      if (chunk.length > 2) bytes.push((n >> 8) & 255);
      if (chunk.length > 3) bytes.push(n & 255);
    }
    return bytes;
  }
  function check(bytes) {
    let s = 0x5a;
    for (const b of bytes) s = (Math.imul(s, 31) + b) & 255;
    return s;
  }
  const idx = (list, v) => (v == null ? NONE : list.indexOf(v));

  H.encode = function (arms) {
    const t = arms.tinctures || [];
    const bytes = [
      H.FORMAT,
      idx(H.SHAPES, arms.shape),
      idx(H.DIVISIONS, arms.field),
      idx(H.TINCTURES, t[0]),
      idx(H.TINCTURES, t[1]),
      idx(H.ORDINARIES, arms.ordinary),
      idx(H.TINCTURES, arms.ordinaryTincture),
      idx(H.CHARGES, arms.charge),
      arms.counterchanged ? COUNTER : idx(H.TINCTURES, arms.chargeTincture),
    ];
    if (bytes.some((b) => b < 0)) return null;
    bytes.push(check(bytes));
    return 'DH1-' + b64encode(bytes);
  };

  // null for anything that isn't a whole, valid code (spaces and a missing prefix are forgiven)
  H.decode = function (code) {
    const text = String(code || '').trim().replace(/^DH1-/i, '');
    if (!/^[A-Za-z0-9_-]{14}$/.test(text)) return null;
    const bytes = b64decode(text);
    if (!bytes || bytes.length !== 10 || bytes[0] !== 1 || check(bytes.slice(0, 9)) !== bytes[9]) return null;
    const at = (list, b) => (b === NONE ? null : list[b]);
    const plain = at(H.DIVISIONS, bytes[2]) === 'plain';
    const arms = {
      v: H.FORMAT,
      shape: at(H.SHAPES, bytes[1]),
      field: at(H.DIVISIONS, bytes[2]),
      tinctures: plain ? [at(H.TINCTURES, bytes[3])] : [at(H.TINCTURES, bytes[3]), at(H.TINCTURES, bytes[4])],
      ordinary: at(H.ORDINARIES, bytes[5]),
      ordinaryTincture: at(H.TINCTURES, bytes[6]),
      charge: at(H.CHARGES, bytes[7]),
      chargeTincture: bytes[8] === COUNTER ? null : at(H.TINCTURES, bytes[8]),
      counterchanged: bytes[8] === COUNTER,
    };
    if (!arms.shape || !arms.field || !arms.ordinary || !arms.charge || arms.tinctures.some((x) => !x)) return null;
    if (arms.ordinary === 'none') arms.ordinaryTincture = null;
    if (arms.charge === 'none') { arms.chargeTincture = null; arms.counterchanged = false; }
    return arms;
  };
})(typeof globalThis !== 'undefined' ? globalThis : this);
