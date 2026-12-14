// DovahHeraldry: the Herald tab (DHR-9), heraldic arms and (banner.js) banners. A thin editor: the DLL draws every shield and keeps the arms
// (docs/DESIGN.md §5, §8); this page lays out the layers, asks for thumbnail grids, and sends what the player picks.
// Every word on the page goes through t() and the catalogue (tools/localization/catalog.txt), in DovahHub's language.
(function (root) {
  'use strict';

  // ---- words -----------------------------------------------------------------------------------------------------
  // The language comes from DovahHeraldry (its Language setting, "Follow DovahHub" by default), with every reply to
  // "state"; until the first reply, English. DovahHub's own page language isn't a supported module API (DHUB-58).
  let language = 'en';
  function t(key) {
    const table = language !== 'en' && root.DovahHeraldryLocales ? root.DovahHeraldryLocales[language] : null;
    return (table && table[key]) || key;
  }

  // ---- the arms model (src/core/heraldry/Arms.h), as the page edits it -------------------------------------------
  const SHAPES = [['heater', 'Heater'], ['kite', 'Kite'], ['round', 'Round'], ['imperial', 'Imperial'], ['banner', 'Banner']];
  const DIVISIONS = [['plain', 'Plain'], ['perPale', 'Per pale'], ['perFess', 'Per fess'], ['perBend', 'Per bend'], ['perBendSinister', 'Per bend sinister'],
    ['quarterly', 'Quarterly'], ['perChevron', 'Per chevron'], ['gyronny', 'Gyronny'], ['paly', 'Paly'], ['barry', 'Barry'], ['chequy', 'Chequy'],
    ['perSaltire', 'Per saltire'], ['bendy', 'Bendy'], ['bendySinister', 'Bendy sinister']];  // DHR-17: the last three
  const TINCTURES = [['or', 'Gold'], ['argent', 'Silver'], ['gules', 'Red'], ['azure', 'Blue'], ['vert', 'Green'], ['sable', 'Black'], ['purpure', 'Purple']];
  // the furs (DHR-33): for the field and the ordinaries, not for charges
  const FURS = [['ermine', 'Ermine'], ['vair', 'Vair'], ['potent', 'Potent']];
  const FIELD_TINCTURES = TINCTURES.concat(FURS);
  // lines of partition (DHR-33), and the divisions that take one (TakesLine in Arms.h); every ordinary but the bordure does
  const LINES = [['straight', 'Straight'], ['wavy', 'Wavy'], ['embattled', 'Embattled'], ['indented', 'Indented'], ['engrailed', 'Engrailed'],
    ['invected', 'Invected'], ['dancetty', 'Dancetty'], ['nebuly', 'Nebuly'], ['raguly', 'Raguly'], ['dovetailed', 'Dovetailed']];
  const TAKES_LINE = ['perPale', 'perFess', 'perBend', 'perBendSinister', 'quarterly', 'perChevron', 'paly', 'barry', 'perSaltire', 'bendy', 'bendySinister'];
  const METALS = ['or', 'argent'];
  const MAINS = [['fess', 'Fess'], ['pale', 'Pale'], ['bend', 'Bend'], ['chevron', 'Chevron'], ['cross', 'Cross'], ['saltire', 'Saltire'], ['pile', 'Pile'], ['pall', 'Pall'],
    ['bars', 'Two bars'], ['chevronels', 'Two chevronels'], ['bendlets', 'Two bendlets']];
  const CHARGES = [['dragon', 'Dragon'], ['wolf', "Wolf's head"], ['wolfRampant', 'Rampant wolf'], ['bear', 'Walking bear'], ['bearRampant', 'Rampant bear'],
    ['horse', "Horse's head"], ['horseRampant', 'Rampant horse'], ['hawk', 'Hawk'], ['sabreCat', "Sabre cat's head"], ['sabreCatRampant', 'Rampant sabre cat'],
    ['mammoth', 'Mammoth'], ['mammothRampant', 'Rampant mammoth'], ['elk', 'Elk'], ['goat', 'Goat'], ['tree', 'Tree'], ['sword', 'Sword'], ['axe', 'Axe'], ['crown', 'Crown'], ['moon', 'Moon'], ['sun', 'Sun'], ['tower', 'Tower'], ['ship', 'Ship'], ['anvil', 'Anvil'],
    ['eye', 'Eye with rays'], ['battleAxe', 'Battle-axe'], ['lozenge', 'Lozenge over a ring'], ['hand', 'Open hand'],  // DHR-20: the guilds' offices
    ['cogwheel', 'Cogwheel']];  // DHR-20: the first Reclamator
  // DHR-43: the pickers whose choice is small on the whole shield show a close-up of where it is; the big shield
  // beside them still shows the whole result
  const CLOSE_UP = { onChief: 'chief', chiefColour: 'chief', chiefCount: 'chiefStrip', chiefLine: 'chiefEdge', fieldLine: 'centre', ordinaryLine: 'centre', armed: 'centre', langued: 'centre',
    crowned: 'centre', holding: 'centre', heldColour: 'centre', posture: 'centre', helm: 'achievement', crest: 'achievement', crestColour: 'achievement',
    supporters: 'achievement' };
  // DHR-20: how each part not earned yet is earned
  const EARN_HINTS = { dragon: "Greyed for now: the dragon is mine to bear once I've taken a dragon's soul.",
    sovngarde: "Greyed for now: the sun is mine to bear once I've walked in Sovngarde.",
    // DHR-20, guild offices
    'arch-mage': "Greyed for now: the eye with rays is mine to bear once I'm Arch-Mage.",
    harbinger: "Greyed for now: the battle-axe is mine to bear once I'm Harbinger.",
    'guild-master': "Greyed for now: the lozenge over a ring is mine to bear once I'm Guild Master.",
    listener: "Greyed for now: the open hand is mine to bear once I'm the Listener.",
    // DHR-20, sibling deeds
    foal: "Greyed for now: the horse in every posture is mine to bear once a foal of mine is born.",
    reclamator: "Greyed for now: the cogwheel is mine to bear once I've built a Reclamator." };
  // the charges each grant opens, for a refused set's note
  const CHARGE_GRANTS = { dragon: 'dragon', sun: 'sovngarde', eye: 'arch-mage', battleAxe: 'harbinger', lozenge: 'guild-master', hand: 'listener', cogwheel: 'reclamator' };
  // DHR-20, thanes: the nine holds, for a Thane's canton. DHR-68: a hint for each, naming the hold
  const HOLDS = [['haafingar', 'Haafingar'], ['reach', 'The Reach'], ['whiterun', 'Whiterun'], ['eastmarch', 'Eastmarch'], ['rift', 'The Rift'], ['pale', 'The Pale'],
    ['falkreath', 'Falkreath'], ['hjaalmarch', 'Hjaalmarch'], ['winterhold', 'Winterhold']];
  const THANE_HINT = 'Become Thane of {0} first.';
  for (const [id] of HOLDS) EARN_HINTS['thane-' + id] = THANE_HINT;
  // DHR-68: the holds whose Thane the game couldn't say, from the last state reply. Here, not on the page's state,
  // because the layer table below is built before (and outside) the page.
  let thaneUnread = [];
  // a grant's hint in the player's language, the hold named for a Thane's canton
  function earnHint(grant) {
    const hold = grant && grant.startsWith('thane-') && HOLDS.find(([id]) => 'thane-' + id === grant);
    return hold ? t(THANE_HINT).replace('{0}', t(hold[1])) : EARN_HINTS[grant] ? t(EARN_HINTS[grant]) : '';
  }

  // ---- DHR-69: the Custom editor's grid, out here so the page tests can drive it ------------------------------------
  // Eight cells per little-endian 24-bit word, as in Drawn.h.
  function paintHex(cells) {
    let hex = '';
    for (let i = 0; i < cells.length; i += 8) {
      let word = 0;
      for (let k = 0; k < 8; ++k) word |= cells[i + k] << (3 * k);
      for (let k = 0; k < 3; ++k) hex += ((word >> (8 * k)) & 255).toString(16).padStart(2, '0');
    }
    return hex;
  }

  function paintCells(hex, side) {
    const cells = new Uint8Array(side * side);
    if (typeof hex !== 'string' || hex.length !== cells.length * 3 / 4) return cells;
    for (let i = 0; i < cells.length; i += 8) {
      const at = i * 3 / 4;
      let word = 0;
      for (let k = 0; k < 3; ++k) word |= parseInt(hex.slice(at + 2 * k, at + 2 * k + 2), 16) << (8 * k);
      for (let k = 0; k < 8; ++k) cells[i + k] = (word >> (3 * k)) & 7;
    }
    return cells;
  }

  // every cell on the straight line from one cell to another, so a quick stroke leaves no gaps
  function strokeCells(side, from, to, paint) {
    if (from < 0) { paint(to); return; }
    const x0 = from % side, y0 = Math.floor(from / side), x1 = to % side, y1 = Math.floor(to / side);
    const steps = Math.max(Math.abs(x1 - x0), Math.abs(y1 - y0));
    for (let i = 1; i <= steps; ++i)
      paint(Math.round(y0 + (y1 - y0) * i / steps) * side + Math.round(x0 + (x1 - x0) * i / steps));
  }

  const PAINT_UNDO = 40;  // strokes kept to undo
  // DHR-97: the mirror and fill buttons, on both grids (the player approved the mockup, 22 Nov)
  const GRID_TOOLS = true;
  // DHR-98: the "How it wears" strip (the player approved the mockup, 22 Nov)
  const WEARS_STRIP = true;
  // DHR-100: the house livery's choice and who wears what, under the party (the player approved the mockup, 23 Nov)
  const LIVERY_UI = true;
  const LIVERIES = [['none', 'Their own arms'], ['bordure', 'Yours with a bordure'], ['label', 'Yours with a label'], ['crescent', 'Yours with a crescent'],
    ['mullet', 'Yours with a mullet']];
  const WORN_PIECES = [['shield', 'Shield'], ['cape', 'Cape'], ['tabard', 'Tabard'], ['barding', 'Barding']];
  // who in the party wears what of ours, from the party reply: those wearing anything, in the party's order, each with
  // the pieces' names (in WORN_PIECES' order) and whether the arms they show are the house livery
  function wearingSummary(party) {
    return (Array.isArray(party) ? party : []).filter((m) => Array.isArray(m.wears) && m.wears.length).map((m) => ({
      key: m.key, self: !!m.self, name: m.name, livery: !!m.livery,
      pieces: WORN_PIECES.filter(([id]) => m.wears.includes(id)).map(([, label]) => label),
    }));
  }
  // what the strip shows, in its order: the "wears" reply's key, and the piece's name
  const WEARS = [['painted', 'Shield'], ['cape', 'Cape'], ['tabard', 'Tabard'], ['barding', 'Barding'], ['cloth', 'Banner']];
  // the strip's figures from a "wears" reply: the pieces it drew, in order; none for an error or an empty reply
  function wearsFigures(reply) {
    if (!reply || reply.error) return [];
    return WEARS.filter(([key]) => typeof reply[key] === 'string' && reply[key].startsWith('<svg')).map(([key, label]) => ({ key, label, svg: reply[key] }));
  }
  // A draft of these arms' paint: the shape, the background (a tincture's place in TINCTURES), the brush (0 the eraser,
  // 1 to 7 a tincture), the cells, the cursor (in the middle), and the strokes to undo. DHR-97: the mirror (each cell
  // painted with its twin across the middle) and the tool (the brush, or the fill).
  function paintDraft(arms, side) {
    const base = TINCTURES.findIndex(([id]) => id === arms.field.tinctures[0]);
    return { side, shape: arms.shape, background: base < 0 ? 3 : base, brush: base === 0 ? 2 : 1, cells: paintCells(arms.paint, side),
      undo: [], cursor: Math.floor(side * side / 2) + Math.floor(side / 2), mirror: false, tool: 'brush' };
  }
  // DHR-97: "Draw a charge" on the same draft: two colours (0 empty, 1 drawn), and A turns a cell over (toggle)
  function drawDraft(cells, side) {
    return { side, cells: Uint8Array.from(cells, (on) => (on ? 1 : 0)), brush: 1, toggle: true, undo: [], cursor: 0, mirror: false, tool: 'brush' };
  }
  function paintRemember(draft, before) {
    draft.undo.push(before || draft.cells.slice());
    if (draft.undo.length > PAINT_UNDO) draft.undo.shift();
  }
  // DHR-97: a cell's twin across the grid's upright middle, for the mirror
  const gridTwin = (side, i) => Math.floor(i / side) * side + (side - 1 - i % side);
  // a cell given a colour, and with the mirror on its twin too; the cells it changed
  function gridSet(draft, i, value) {
    const changed = [];
    for (const at of draft.mirror ? [i, gridTwin(draft.side, i)] : [i])
      if (draft.cells[at] !== value && !changed.includes(at)) {
        draft.cells[at] = value;
        changed.push(at);
      }
    return changed;
  }
  // the cells touching a_at of its colour (side by side, not corner to corner) given another, and with the mirror on
  // those touching its twin; the cells it changed
  function gridFlood(draft, at, value) {
    const { side, cells } = draft;
    const changed = [];
    for (const start of draft.mirror ? [at, gridTwin(side, at)] : [at]) {
      const from = cells[start];
      if (from === value) continue;
      const todo = [start];
      while (todo.length) {
        const i = todo.pop();
        if (cells[i] !== from) continue;
        cells[i] = value;
        changed.push(i);
        const x = i % side;
        if (x > 0) todo.push(i - 1);
        if (x < side - 1) todo.push(i + 1);
        if (i >= side) todo.push(i - side);
        if (i + side < cells.length) todo.push(i + side);
      }
    }
    return changed;
  }
  function paintUndo(draft) {
    if (!draft.undo.length) return false;
    draft.cells.set(draft.undo.pop());
    return true;
  }
  // One move on the grid, from the controller (DovahHub's MeridianInput events) or the keyboard (paintKey). The
  // directions move the cursor; A paints its cell with the brush and X erases it, each a stroke of its own; Y undoes the
  // last stroke; LB and RB change the brush. What changed: 'cursor', 'cell', 'cells' or 'brush'; 'none' for a move
  // taken that changed nothing; false for one it doesn't take. DHR-97: on a toggle draft ("Draw a charge") A turns the
  // cell over and LB and RB are left alone; with the mirror on the twin is painted too, and with the fill tool A floods.
  function paintAction(draft, event) {
    const side = draft.side;
    const dirs = { left: [-1, 0], right: [1, 0], up: [0, -1], down: [0, 1] };
    const phase = event.phase || 'press';
    if (dirs[event.action]) {
      if (phase !== 'press' && phase !== 'repeat') return false;
      const x = Math.min(side - 1, Math.max(0, draft.cursor % side + dirs[event.action][0]));
      const y = Math.min(side - 1, Math.max(0, Math.floor(draft.cursor / side) + dirs[event.action][1]));
      draft.cursor = y * side + x;
      return 'cursor';
    }
    if (phase !== 'press') return false;
    if (event.action === 'accept' || event.action === 'secondary') {
      const colour = event.action === 'secondary' ? 0 : draft.toggle ? (draft.cells[draft.cursor] ? 0 : 1) : draft.brush;
      const before = draft.cells.slice();
      const changed = event.action === 'accept' && draft.tool === 'fill' ? gridFlood(draft, draft.cursor, colour) : gridSet(draft, draft.cursor, colour);
      if (!changed.length) return 'none';
      paintRemember(draft, before);
      return changed.length === 1 && changed[0] === draft.cursor ? 'cell' : 'cells';
    }
    if (event.action === 'tertiary') return paintUndo(draft) ? 'cells' : 'none';
    if (draft.toggle) return false;
    if (event.action === 'previousTab' || event.action === 'nextTab') {
      draft.brush = (draft.brush + (event.action === 'nextTab' ? 1 : -1) + 8) % 8;
      return 'brush';
    }
    return false;
  }
  // the keyboard as the controller: the arrows, Space or Enter to paint, Delete or Backspace to erase, Ctrl+Z to undo,
  // [ and ] to change the brush
  function paintKey(event) {
    if ((event.ctrlKey || event.metaKey) && (event.key === 'z' || event.key === 'Z')) return { action: 'tertiary', phase: 'press' };
    const keys = { ArrowLeft: 'left', ArrowRight: 'right', ArrowUp: 'up', ArrowDown: 'down', ' ': 'accept', Enter: 'accept', Delete: 'secondary',
      Backspace: 'secondary', '[': 'previousTab', ']': 'nextTab' };
    return keys[event.key] ? { action: keys[event.key], phase: event.repeat ? 'repeat' : 'press' } : null;
  }
  // DHR-18: the beasts drawn with claws, teeth and a tongue
  const ARMED = ['wolfRampant', 'bearRampant', 'sabreCatRampant'];
  // DHR-89: and a pack's charge whose drawing has them (its "armed" and "langued" in the DLL's packs list). A pack that
  // isn't loaded keeps what its charge bears, as the DLL does; only a loaded one offers the layer.
  function takes(id, part, offered) {
    if (ARMED.includes(id)) return true;
    if (typeof id !== 'string' || !id.startsWith('pack:')) return false;
    const p = PACKS.find((x) => x.id === id);
    return p ? !!p[part] : !offered;
  }
  // DHR-50: what is round the shield. While one of these layers is open, the big view is the whole achievement.
  const HELMS = [['auto', 'Iron (by rank)'], ['iron', 'Iron'], ['gold', 'Gold'], ['none', 'None']];
  const SUPPORTERS = [['none', 'None'], ['sabreCats', 'Sabre cats'], ['wolves', 'Wolves'], ['bears', 'Bears'], ['horses', 'Horses'], ['horseAndWolf', 'A horse and a wolf']];
  const ACHIEVEMENT_LAYERS = ['helm', 'crest', 'crestColour', 'supporters'];
  // DHR-51: the charges the loaded charge packs give, as the DLL lists them ({ id: 'pack:beasts/griffin', label }); the
  // labels are the packs' own, already in the chosen language
  let PACKS = [];
  const achOf = (a) => Object.assign({ helm: 'auto', supporters: 'none', motto: '' }, (a && a.achievement) || {});
  const ach = (a) => (a.achievement = achOf(a));
  // DHR-21: the whole beasts, and how each can stand (the bear passant and mammoth statant are charges of their own)
  const WHOLE = ['wolfRampant', 'bearRampant', 'horseRampant', 'sabreCatRampant', 'mammothRampant', 'elk', 'goat'];
  const POSTURES = [['rampant', 'Rearing'], ['passant', 'Walking'], ['statant', 'Standing'], ['sejant', 'Sitting'], ['couchant', 'Lying down']];
  const standsSo = (id, posture) => !posture || posture === 'rampant' ||
    (WHOLE.includes(id) && !(id === 'bearRampant' && posture === 'passant') && !(id === 'mammothRampant' && posture === 'statant'));
  const ARRANGEMENTS = [['single', 'One'], ['two', 'Two side by side'], ['threeTwoAndOne', 'Three, two and one'], ['inPale', 'Three in a column'], ['inFess', 'Three in a row'],
    ['inBend', 'Three on a slant'], ['inOrle', 'Eight round the edge'], ['seme', 'Scattered all over']];  // DHR-18: the last three
  const AROUND = { fess: 3, pale: 2, bend: 2, chevron: 3, cross: 4, saltire: 4, pile: 2, pall: 3, bars: 3, chevronels: 3, bendlets: 2 };
  const COUNT_OF = { single: 1, two: 2, threeTwoAndOne: 3, inPale: 3, inFess: 3, inBend: 3, inOrle: 8, seme: 1 };

  const copy = (x) => JSON.parse(JSON.stringify(x));
  // JSON with keys sorted, so two specs compare equal whatever order their keys were set in
  const canon = (x) => JSON.stringify(x, (k, v) => (v && typeof v === 'object' && !Array.isArray(v) ? Object.keys(v).sort().reduce((o, key) => ((o[key] = v[key]), o), {}) : v));
  const isMetal = (t0) => METALS.includes(t0);
  const plainField = (a) => a.field.division === 'plain';
  const ordinary = (a, type) => (a.ordinaries || []).find((o) => o.type === type);
  const main = (a) => (a.ordinaries || []).find((o) => AROUND[o.type]);
  const group = (a, place) => (a.charges || []).find((g) => (g.place || 'field') === place);

  // a tincture that reads on the field: the other class on a plain field, neither of a divided field's tinctures
  function contrast(a, avoid) {
    const f = a.field.tinctures;
    const ok = TINCTURES.map((x) => x[0]).filter((x) => (plainField(a) ? isMetal(x) !== isMetal(f[0]) : !f.includes(x)) && !(avoid || []).includes(x));
    return ok[0] || 'argent';
  }

  // Keep a spec well-formed after a change, as the DLL's Structure() wants it: counts follow the main ordinary or the
  // arrangement, a group on the chief needs a chief, counterchanging needs a divided field.
  function tidy(a) {
    a.ordinaries = a.ordinaries || [];
    // DHR-23: a drawing goes only with the drawn charge
    for (const g of a.charges || []) if (g.id !== 'drawn') delete g.drawn;
    a.charges = (a.charges || []).filter((g) => (g.place || 'field') !== 'onChief' || ordinary(a, 'chief'));
    const m = main(a);
    for (const g of a.charges) {
      if ((g.place || 'field') === 'onChief') {
        g.arrangement = g.count === 3 ? 'inFess' : 'single';
        continue;
      }
      if (m) {
        g.count = AROUND[m.type];
        g.arrangement = 'single';
      } else {
        g.count = COUNT_OF[g.arrangement] || 1;
      }
      // claws and a tongue only on the beasts that have them, and only in a tincture other than the beast's
      for (const part of ['armed', 'langued']) if (!takes(g.id, part) || g[part] === g.tincture) delete g[part];
      if (!ARMED.includes(g.id)) { delete g.crowned; delete g.holding; }
      if (g.posture === 'rampant' || !standsSo(g.id, g.posture)) delete g.posture;
      if (g.counterchanged && plainField(a)) {
        delete g.counterchanged;
        g.tincture = contrast(a);
      }
    }
    if (plainField(a)) a.field.tinctures = a.field.tinctures.slice(0, 1);
    if (!TAKES_LINE.includes(a.field.division)) a.field.line = 'straight';
    return a;
  }

  // a new colour keeps the ordinary's line
  function withOrdinary(a, type, tincture) {
    const old = ordinary(a, type);
    a.ordinaries = (a.ordinaries || []).filter((o) => o.type !== type);
    if (tincture) a.ordinaries.push({ type, line: (old && old.line) || 'straight', tincture });
    return a;
  }

  // ---- DHR-99: quartering --------------------------------------------------------------------------------------------
  // The coats the player's arms can be quartered with, as the DLL's quarter-coats reply lists them (the spouse's when
  // married, the saved designs), and whether the arms shown are the player's (a follower's can't be quartered).
  let quarterCoats = { spouse: null, designs: [] };
  let quarterAllowed = true;
  // the arms alone, then quarterly with each coat: the spouse's (kept in step with theirs by the DLL), then each design
  function quarterOptions(a) {
    const base = copy(a);
    delete base.marshal;
    const out = [['Your arms alone', base]];
    const quartered = (kind, arms) => Object.assign(copy(base), { marshal: { kind, arms: copy(arms) } });
    if (quarterCoats.spouse && quarterCoats.spouse.arms) out.push(["Quarterly with your spouse's", quartered('quarterlySpouse', quarterCoats.spouse.arms)]);
    for (const d of quarterCoats.designs || []) if (d && d.arms) out.push([d.name, quartered('quarterlyCopy', d.arms)]);
    return out;
  }

  // ---- the layers ---------------------------------------------------------------------------------------------------
  // Each layer: what it's called, which roll lock keeps it, whether it applies to these arms, and its options (a label
  // and the arms the option makes).
  const LAYERS = [
    { id: 'shape', label: 'Shape', lock: 'shape', options: (a) => SHAPES.map(([id, label]) => [label, Object.assign(copy(a), { shape: id })]) },
    { id: 'paint', label: 'Custom', options: () => [] },
    {
      id: 'field', label: 'Field', lock: 'field',
      options: (a) => DIVISIONS.map(([id, label]) => {
        const b = copy(a);
        b.field.division = id;
        if (id !== 'plain' && b.field.tinctures.length < 2) {
          // the other class from the first, and none the ordinaries already use, so the new half reads against them
          const used = (b.ordinaries || []).map((o) => o.tincture);
          const pool = TINCTURES.map((x) => x[0]).filter((x) => isMetal(x) !== isMetal(b.field.tinctures[0]));
          b.field.tinctures = [b.field.tinctures[0], pool.find((x) => !used.includes(x)) || pool[0]];
        }
        return [label, tidy(b)];
      }),
    },
    {
      id: 'fieldLine', label: 'Line of partition', lock: 'field', when: (a) => TAKES_LINE.includes(a.field.division),
      options: (a) => LINES.map(([id, label]) => { const b = copy(a); b.field.line = id; return [label, b]; }),
    },
    { id: 'colour1', label: 'First colour', lock: 'tinctures', options: (a) => FIELD_TINCTURES.map(([id, label]) => { const b = copy(a); b.field.tinctures[0] = id; return [label, tidy(b)]; }) },
    { id: 'colour2', label: 'Second colour', lock: 'tinctures', when: (a) => !plainField(a), options: (a) => FIELD_TINCTURES.map(([id, label]) => { const b = copy(a); b.field.tinctures[1] = id; return [label, tidy(b)]; }) },
    {
      id: 'ordinary', label: 'Ordinary', lock: 'ordinaries',
      options: (a) => [['None', null]].concat(MAINS.map(([id, label]) => [label, id])).map(([label, id]) => {
        const b = copy(a);
        const m = main(b);
        b.ordinaries = b.ordinaries.filter((o) => !AROUND[o.type]);
        if (id) b.ordinaries.unshift({ type: id, line: (m && m.line) || 'straight', tincture: m ? m.tincture : contrast(b) });
        return [label, tidy(b)];
      }),
    },
    { id: 'ordinaryColour', label: 'Ordinary colour', lock: 'ordinaries', when: (a) => !!main(a), options: (a) => FIELD_TINCTURES.map(([id, label]) => { const b = copy(a); main(b).tincture = id; return [label, b]; }) },
    { id: 'ordinaryLine', label: 'Ordinary line', lock: 'ordinaries', when: (a) => !!main(a), options: (a) => LINES.map(([id, label]) => { const b = copy(a); main(b).line = id; return [label, b]; }) },
    { id: 'chief', label: 'Chief', lock: 'ordinaries', options: (a) => [['None', null]].concat(FIELD_TINCTURES.map(([id, label]) => [label, id])).map(([label, id]) => [label, tidy(withOrdinary(copy(a), 'chief', id))]) },
    { id: 'chiefLine', label: 'Chief line', lock: 'ordinaries', when: (a) => !!ordinary(a, 'chief'), options: (a) => LINES.map(([id, label]) => { const b = copy(a); ordinary(b, 'chief').line = id; return [label, b]; }) },
    { id: 'bordure', label: 'Bordure', lock: 'ordinaries', options: (a) => [['None', null]].concat(FIELD_TINCTURES.map(([id, label]) => [label, id])).map(([label, id]) => [label, tidy(withOrdinary(copy(a), 'bordure', id))]) },
    // DHR-17: a canton in the dexter chief, over the bordure
    // a canton takes the place of a Thane's canton, and the other way round
    { id: 'canton', label: 'Canton', lock: 'ordinaries', options: (a) => [['None', null]].concat(FIELD_TINCTURES.map(([id, label]) => [label, id])).map(([label, id]) => {
      const b = withOrdinary(copy(a), 'canton', id);
      if (id) { delete b.thane; delete b.augmentation; }
      return [label, tidy(b)];
    }) },
    // DHR-20, thanes: a hold's canton, where a canton lies, for the hold whose Thane I am
    // DHR-20, augmentations: and the dragon's canton of honour, last, with the whole dragon or its head
    // DHR-68: a hold whose Thane the game can't say is left out, unless these arms bear its canton already
    { id: 'thane', label: "Thane's canton", lock: 'ordinaries', options: (a) => [['None', null]].concat(HOLDS.filter(([id]) => a.thane === id || !thaneUnread.includes(id)).map(([id, label]) => [label, id]), [["Dragon's canton", 'dragon'], ["Dragon's head canton", 'dragonHead']]).map(([label, id]) => {
      const b = copy(a);
      delete b.thane;
      delete b.augmentation;
      if (id) {
        if (id === 'dragon' || id === 'dragonHead') b.augmentation = id; else b.thane = id;
        b.ordinaries = (b.ordinaries || []).filter((o) => o.type !== 'canton');
      }
      return [label, tidy(b)];
    }) },
    {
      id: 'charges', label: 'Charges', lock: 'fieldCharges',
      options: (a) => [['None', null]].concat(CHARGES.map(([id, label]) => [label, id])).map(([label, id]) => {
        const b = copy(a);
        const g = group(b, 'field');
        b.charges = b.charges.filter((x) => (x.place || 'field') !== 'field');
        if (id) b.charges.unshift(Object.assign({ arrangement: 'single', count: 1, place: 'field', tincture: contrast(b) }, g || {}, { id }));
        return [label, tidy(b)];
      }),
    },
    // DHR-51: the charges from charge packs, when any are installed
    {
      id: 'packCharges', label: 'From packs', lock: 'fieldCharges', when: () => PACKS.length > 0,
      options: (a) => PACKS.map((p) => {
        const b = copy(a);
        const g = group(b, 'field');
        b.charges = b.charges.filter((x) => (x.place || 'field') !== 'field');
        b.charges.unshift(Object.assign({ arrangement: 'single', count: 1, place: 'field', tincture: contrast(b) }, g || {}, { id: p.id }));
        return [p.label, tidy(b)];
      }),
    },
    // DHR-23: a charge of my own, drawn on a 32 x 32 grid and traced by the DLL; the grid shows in place of the options
    { id: 'draw', label: 'Draw a charge', lock: 'fieldCharges', editor: true, options: () => [] },
    {
      id: 'chargeColour', label: 'Charge colour', lock: 'fieldCharges', when: (a) => !!group(a, 'field'),
      options: (a) => TINCTURES.map(([id, label]) => [label, id]).concat(plainField(a) ? [] : [['Both colours, swapped', 'counterchanged']]).map(([label, id]) => {
        const b = copy(a);
        const g = group(b, 'field');
        if (id === 'counterchanged') { g.counterchanged = true; delete g.tincture; } else { delete g.counterchanged; g.tincture = id; }
        return [label, b];
      }),
    },
    // DHR-21: how a whole beast stands
    {
      id: 'posture', label: 'Posture', lock: 'fieldCharges', when: (a) => !!group(a, 'field') && WHOLE.includes(group(a, 'field').id),
      options: (a) => POSTURES.filter(([id]) => standsSo(group(a, 'field').id, id)).map(([id, label]) => {
        const b = copy(a);
        const g = group(b, 'field');
        if (id === 'rampant') delete g.posture; else g.posture = id;
        return [label, tidy(b)];
      }),
    },
    // DHR-18: a rampant wolf, bear or sabre cat's claws and teeth, and its tongue, in a tincture of their own
    ...['armed', 'langued'].map((part) => ({
      id: part, label: part === 'armed' ? 'Claws and teeth' : 'Tongue', lock: 'fieldCharges', when: (a) => !!group(a, 'field') && takes(group(a, 'field').id, part, true),
      options: (a) => [['Same as the beast', null]].concat(TINCTURES.map(([id, label]) => [label, id])).map(([label, id]) => {
        const b = copy(a);
        const g = group(b, 'field');
        if (id) g[part] = id; else delete g[part];
        return [label, tidy(b)];
      }),
    })),
    {
      id: 'crowned', label: 'Crown', lock: 'fieldCharges', when: (a) => !!group(a, 'field') && ARMED.includes(group(a, 'field').id),
      options: (a) => [['None', null]].concat(TINCTURES.map(([id, label]) => [label, id])).map(([label, id]) => {
        const b = copy(a);
        const g = group(b, 'field');
        if (id) g.crowned = id; else delete g.crowned;
        return [label, tidy(b)];
      }),
    },
    {
      id: 'holding', label: 'Holding', lock: 'fieldCharges', when: (a) => !!group(a, 'field') && ARMED.includes(group(a, 'field').id),
      options: (a) => [['None', null], ['Sword', 'sword'], ['Axe', 'axe']].map(([label, id]) => {
        const b = copy(a);
        const g = group(b, 'field');
        if (id) g.holding = { id, tincture: (g.holding && g.holding.tincture) || 'or' }; else delete g.holding;
        return [label, tidy(b)];
      }),
    },
    {
      id: 'heldColour', label: 'Held colour', lock: 'fieldCharges', when: (a) => !!group(a, 'field') && !!group(a, 'field').holding,
      options: (a) => TINCTURES.map(([id, label]) => { const b = copy(a); group(b, 'field').holding.tincture = id; return [label, b]; }),
    },
    {
      id: 'arrangement', label: 'Arrangement', lock: 'fieldCharges', when: (a) => !!group(a, 'field') && !main(a),
      options: (a) => ARRANGEMENTS.map(([id, label]) => { const b = copy(a); group(b, 'field').arrangement = id; return [label, tidy(b)]; }),
    },
    {
      id: 'onChief', label: 'On the chief', lock: 'chiefCharges', when: (a) => !!ordinary(a, 'chief'),
      options: (a) => [['None', null]].concat(CHARGES.map(([id, label]) => [label, id])).map(([label, id]) => {
        const b = copy(a);
        const g = group(b, 'onChief');
        b.charges = b.charges.filter((x) => (x.place || 'field') !== 'onChief');
        const chief = ordinary(b, 'chief');
        if (id) b.charges.push(Object.assign({ count: 3, place: 'onChief', tincture: isMetal(chief.tincture) ? 'gules' : 'or' }, g || {}, { id }));
        return [label, tidy(b)];
      }),
    },
    { id: 'chiefColour', label: 'Colour on the chief', lock: 'chiefCharges', when: (a) => !!group(a, 'onChief'), options: (a) => TINCTURES.map(([id, label]) => { const b = copy(a); group(b, 'onChief').tincture = id; return [label, b]; }) },
    { id: 'chiefCount', label: 'How many on the chief', lock: 'chiefCharges', when: (a) => !!group(a, 'onChief'), options: (a) => [[1, 'One'], [3, 'Three']].map(([n, label]) => { const b = copy(a); group(b, 'onChief').count = n; return [label, tidy(b)]; }) },
    // DHR-50: the helm (and its mantling), the crest on it, and the supporters; a roll leaves all of them as they are
    // DHR-99: the player's arms quarterly with the spouse's or a saved design (no lock: a roll makes new arms alone)
    { id: 'quarter', label: 'Quartering', when: () => quarterAllowed, options: (a) => quarterOptions(a) },
    { id: 'helm', label: 'Helm', lock: 'achievement', options: (a) => HELMS.map(([id, label]) => { const b = copy(a); ach(b).helm = id; return [label, b]; }) },
    {
      id: 'crest', label: 'Crest', lock: 'achievement', when: (a) => achOf(a).helm !== 'none',
      options: (a) => [['None', null]].concat(CHARGES.map(([id, label]) => [label, id])).map(([label, id]) => {
        const b = copy(a);
        const x = ach(b);
        if (id) x.crest = { id, tincture: (x.crest && x.crest.tincture) || 'or' }; else delete x.crest;
        return [label, b];
      }),
    },
    { id: 'crestColour', label: 'Crest colour', lock: 'achievement', when: (a) => achOf(a).helm !== 'none' && !!achOf(a).crest, options: (a) => TINCTURES.map(([id, label]) => { const b = copy(a); ach(b).crest.tincture = id; return [label, b]; }) },
    { id: 'supporters', label: 'Supporters', lock: 'achievement', options: (a) => SUPPORTERS.map(([id, label]) => { const b = copy(a); ach(b).supporters = id; return [label, b]; }) },
  ];

  // ---- the page -------------------------------------------------------------------------------------------------------
  // THEME: the suite's kit (theme/dovah-theme.css, copied unchanged from DovahHub). DovahHub links it itself from the
  // version that ships it; before that, the tab links its own copy from its own folder (so the kit's fonts are found),
  // ahead of herald.css. Never both: two copies would declare the same fonts twice.
  function ensureKit(doc) {
    if (!doc || !doc.head || doc.querySelector('link[data-dher-kit]')) return;
    const view = doc.defaultView;
    if (view && view.getComputedStyle(doc.documentElement).getPropertyValue('--dv-accent').trim()) return;
    const link = doc.createElement('link');
    link.rel = 'stylesheet';
    link.href = 'modules/heraldry/theme/dovah-theme.css';
    link.setAttribute('data-dher-kit', '');
    doc.head.insertBefore(link, doc.querySelector('style[data-module-files="heraldry"]'));
  }

  function start(mod) {
    ensureKit(typeof document !== 'undefined' ? document : null);
    const $ = (name) => mod.root.querySelector(`[data-dher="${name}"]`);
    const state = { arms: null, problems: [], rule: true, layer: 'shape', locks: {}, history: [], busy: false, grid: 0, big: 0, mode: 'heraldic', actor: 'player', party: [], difference: 'none', game: null };
    mod = saveGuarded(mod, state, () => load());  // DHR-115: the banner editor's calls too
    // the banner editor (banner.js, DHR-27): the second view, beside the heraldic arms
    const banner = root.DovahHeraldryBanner ? root.DovahHeraldryBanner.create(mod, { t, copyText }) : null;
    // the Family view (family.js, DHR-49): DovahHub's family and their arms
    const family = root.DovahHeraldryFamily ? root.DovahHeraldryFamily.create(mod, {
      t,
      onEdit: async (key) => { if (!state.party.some((m) => m.key === key)) await loadParty(); await chooseWho(key); showMode('heraldic'); },
      onReset: async (key) => { await resetToFamily(key); },
    }) : null;

    // what each rule-of-tincture problem (Problems() in src/core/heraldry/Arms.h) says to the player
    function problemText(code) {
      if (code === 'field-same-class') return t("The field's two colours are both metals or both colours.");
      if (code === 'ordinary-on-field:chief') return t('The chief breaks the rule of tincture.');
      if (code === 'ordinary-on-field:bordure') return t('The bordure breaks the rule of tincture.');
      if (code.indexOf('ordinary-on-field:') === 0) return t('The ordinary breaks the rule of tincture.');
      if (code === 'charges-on-field') return t('The charges break the rule of tincture.');
      if (code === 'charges-on-chief') return t('The charges on the chief break the rule of tincture.');
      if (code === 'bordure-on-chief') return t('The bordure and the chief are the same colour.');
      return t('These arms put metal on metal or colour on colour.');
    }

    function applyWords() {
      for (const el of mod.root.querySelectorAll('[data-i18n]')) el.textContent = t(el.getAttribute('data-i18n'));
      for (const el of mod.root.querySelectorAll('[data-i18n-placeholder]')) el.setAttribute('placeholder', t(el.getAttribute('data-i18n-placeholder')));
      for (const el of mod.root.querySelectorAll('[data-i18n-label]')) el.setAttribute('aria-label', t(el.getAttribute('data-i18n-label')));
      $('machine').hidden = language === 'en';
    }

    function say(key) { $('message').textContent = key ? t(key) : ''; }

    // DHR-98: the arms as the shield, cape, tabard, barding and banner wear them, under the tab's buttons, drawn again a
    // moment after the arms change while the strip is open. Nothing while WEARS_STRIP is off.
    const wears = { open: false, ticket: 0, timer: 0 };
    function drawWears() {
      if (!WEARS_STRIP) return;
      let strip = mod.root.querySelector('.dher__wears');
      if (!strip) {
        strip = document.createElement('div');
        strip.className = 'dher__wears';
        const toggle = document.createElement('button');
        toggle.type = 'button';
        toggle.className = 'dv-chip';
        toggle.setAttribute('data-meridian-id', 'dher-wears');
        toggle.addEventListener('click', () => {
          wears.open = !wears.open;
          drawWears();
        });
        const row = document.createElement('div');
        row.className = 'dher__wears-row';
        strip.append(toggle, row);
        $('actions').after(strip);  // under the buttons, so they stay where they are
      }
      const [toggle, row] = strip.children;
      toggle.textContent = t('How it wears');
      toggle.setAttribute('aria-pressed', String(wears.open));
      row.hidden = !wears.open;
      clearTimeout(wears.timer);
      if (!wears.open || !state.arms) return;
      const ticket = ++wears.ticket;
      wears.timer = setTimeout(async () => {
        const reply = await mod.call('wears', { arms: state.arms });
        if (ticket !== wears.ticket || !wears.open) return;
        row.innerHTML = '';
        for (const figure of wearsFigures(reply)) {
          const item = document.createElement('figure');
          item.classList.add('dher__wears-item', `dher__wears-item--${figure.key}`);
          const art = document.createElement('div');
          art.className = 'dher__wears-art';
          art.innerHTML = figure.svg;  // the DLL's own drawing: no text, scripts or outside references (Render.h)
          const caption = document.createElement('figcaption');
          caption.textContent = t(figure.label);
          item.append(art, caption);
          row.appendChild(item);
        }
      }, 250);
    }

    function show(reply) {
      if (!reply || reply.error || !reply.arms) return false;
      show3d(false);  // DHR-23: any change shows the drawing again
      if (canon(state.arms) !== canon(reply.arms)) state.paintDraft = null;
      state.arms = reply.arms;
      $('arms').innerHTML = reply.svg;
      state.svg = reply.svg;
      drawWears();  // DHR-98
      showImpaled(false);
      placing.origins = {};
      showPlacing();
      $('blazon').readOnly = !!state.arms.paint || !!state.arms.marshal;  // DHR-99: a quartered blazon isn't typed back
      clearTimeout(typing.timer);
      typing.timer = 0;
      showBlazon(state.arms.paint ? reply.blazon.replace(/^Hand-drawn arms/, t('Hand-drawn arms')) : reply.blazon);
      $('code').textContent = reply.code;
      state.problems = reply.problems || [];
      state.locked = reply.locked || [];  // DHR-20: parts these arms bear that aren't earned yet
      $('problems').textContent = state.problems.map(problemText).join(' ');
      state.difference = reply.difference || 'none';
      // DHR-51: a pack's charge whose pack isn't installed shows as a plain roundel: say which pack
      const missing = Array.isArray(reply.missingPacks) ? reply.missingPacks : [];
      if (missing.length) $('problems').textContent = [$('problems').textContent, t("These arms need the charge pack {0}, which isn't installed: a plain roundel stands in.").replace('{0}', missing.join(', '))].filter(Boolean).join(' ');
      state.child = reply.child || 0;  // DHR-49: a child of the family, by birth order
      state.own = !!reply.own;
      $('family-back').hidden = state.actor === 'player' || !state.child || !state.own;
      return true;
    }

    // ---- whose arms (DHR-41): the player, or someone in their party ------------------------------------------------
    async function loadParty() {
      const reply = await mod.call('party', {});
      const before = state.actor;
      state.party = reply && Array.isArray(reply.party) ? reply.party : [];
      state.livery = reply && typeof reply.livery === 'string' ? reply.livery : 'none';  // DHR-100
      // DHR-23: opened from DovahHub's Family page on someone: show them
      if (reply && reply.focus) {
        state.actor = reply.focus;
        if (state.mode === 'family') showMode('heraldic');
      }
      if (!state.party.some((m) => m.key === state.actor)) state.actor = 'player';
      if (before !== state.actor) state.paintDraft = null;
      drawWho();
    }

    function drawWho() {
      const host = $('who');
      host.innerHTML = '';
      const others = state.party.filter((m) => !m.self);
      // with nobody in the party, the row stays away
      $('owners').hidden = !others.length;
      host.hidden = !others.length;
      $('who-label').hidden = !others.length;
      for (const m of state.party) {
        const b = document.createElement('button');
        b.type = 'button';
        b.className = 'dv-chip';
        b.setAttribute('data-dher-who', m.key);
        b.setAttribute('data-meridian-id', 'dher-who-' + m.key.replace(/[^A-Za-z0-9]/g, '-'));
        b.setAttribute('aria-pressed', String(m.key === state.actor));
        const name = document.createElement('span');
        name.textContent = m.self ? t('You') : m.name;
        b.appendChild(name);
        host.appendChild(b);
      }
      const follower = state.actor !== 'player';
      const who = state.party.find((m) => m.key === state.actor);
      $('kicker').textContent = follower && who ? who.name : t('Your arms');  // a follower's name as it is
      for (const b of mod.root.querySelectorAll('[data-dher-mode]')) b.hidden = follower;
      // DHR-49: a child's arms are the family's with their mark; given their own, the family's can come back
      $('difference').hidden = !follower || !!state.child;
      $('family-back').hidden = !follower || !state.child || !state.own;
      for (const b of mod.root.querySelectorAll('[data-dher-diff]')) b.setAttribute('aria-pressed', String(b.getAttribute('data-dher-diff') === state.difference));
      if (follower) $('mode-note').textContent = t('Give them the shield or the cape to wear, or a packed standing banner, and it shows these arms.');
      drawLivery();
    }

    // DHR-100: on your own arms, with anyone in the party: the house livery, and who wears what of ours
    function drawLivery() {
      if (!LIVERY_UI) return;
      let box = mod.root.querySelector('.dher__livery');
      if (!box) {
        box = document.createElement('div');
        box.className = 'dher__livery';
        $('owners').after(box);
      }
      const others = state.party.filter((m) => !m.self);
      box.hidden = state.actor !== 'player' || !others.length;
      if (box.hidden) return;
      box.innerHTML = '';
      const label = document.createElement('span');
      label.className = 'hearth-detail-label';
      label.textContent = t('House livery');
      const chips = document.createElement('div');
      chips.className = 'dher__difference';
      chips.setAttribute('role', 'group');
      chips.setAttribute('aria-label', t('House livery'));
      for (const [id, words] of LIVERIES) {
        const b = document.createElement('button');
        b.type = 'button';
        b.className = 'dv-chip';
        b.setAttribute('aria-pressed', String(id === state.livery));
        b.setAttribute('data-meridian-id', 'dher-livery-' + id);
        const span = document.createElement('span');
        span.textContent = t(words);
        b.appendChild(span);
        b.addEventListener('click', () => chooseLivery(id));
        chips.appendChild(b);
      }
      const note = document.createElement('p');
      note.className = 'hearth-detail-note';
      note.textContent = t('Followers given nothing of their own wear this.');
      box.append(label, chips, note);
      const wearing = wearingSummary(state.party);
      if (!wearing.length) return;
      const title = document.createElement('span');
      title.className = 'hearth-detail-label';
      title.textContent = t('Wearing your arms');
      const list = document.createElement('ul');
      list.className = 'dher__wearing';
      for (const w of wearing) {
        const li = document.createElement('li');
        const who = document.createElement('span');
        who.className = 'dher__wearing-who';
        who.textContent = w.self ? t('You') : w.name;  // a follower's name as it is
        li.appendChild(who);
        if (w.livery) {
          const tag = document.createElement('span');
          tag.className = 'dher__wearing-livery';
          tag.textContent = t('House livery');
          li.appendChild(tag);
        }
        const what = document.createElement('span');
        what.textContent = w.pieces.map((p) => t(p)).join(', ');
        li.appendChild(what);
        list.appendChild(li);
      }
      box.append(title, list);
    }

    async function chooseLivery(kind) {
      if (kind === state.livery || state.busy) return;
      const reply = await mod.call('livery', { kind });
      if (!reply || reply.error) return;
      state.party = Array.isArray(reply.party) ? reply.party : state.party;
      state.livery = typeof reply.livery === 'string' ? reply.livery : kind;
      drawWho();
    }

    async function chooseWho(key) {
      if (key === state.actor || state.busy) return;
      if (placing.pad) leavePlacing();
      state.actor = key;
      state.history = [];
      state.drawing = null;  // DHR-23: their own drawing, from their arms
      state.paintDraft = null;
      if (key !== 'player' && state.mode !== 'heraldic') showMode('heraldic');
      await load();
    }

    async function chooseDifference(kind) {
      if (state.actor === 'player' || state.busy) return;
      const before = state.arms;
      const reply = await mod.call('difference', { actor: state.actor, kind });
      if (show(reply)) {
        if (before) state.history.push(before);
        drawWho();
        drawLayers();
        await drawGrid();
      }
    }

    async function load() {
      let reply = await mod.call('state', { actor: state.actor });
      // another save loaded or a new game since this page last looked: nothing from that game carries over
      if (reply && newGame(state, reply.game)) {
        if (placing.pad) leavePlacing();
        if (banner) banner.reset();
        if (state.actor !== 'player') {
          state.actor = 'player';
          reply = await mod.call('state', { actor: state.actor });
        }
      }
      if (reply && typeof reply.rule === 'boolean') state.rule = reply.rule;
      if (reply) thaneUnread = reply.thaneUnread || [];  // DHR-68
      if (reply && state.actor === 'player') state.spouse = reply.spouse || null;
      // DHR-51: the packs' charges, named in the chosen language. DHR-89: asked again while the list is empty (the packs
      // are read on a worker as the game starts, so a quick first look may find none yet) and when the language changes
      const packsIn = reply && typeof reply.language === 'string' ? reply.language : language;
      if (!state.packsAsked || !PACKS.length || state.packsLanguage !== packsIn) {
        state.packsAsked = true;
        state.packsLanguage = packsIn;
        const packs = await mod.call('packs', {});
        PACKS = packs && Array.isArray(packs.packs) ? packs.packs : [];
      }
      if (reply && typeof reply.language === 'string' && reply.language !== language) {
        language = reply.language;
        applyWords();
      }
      if (!show(reply)) {
        $('arms').textContent = t("I couldn't reach DovahHeraldry. Is it installed and loaded?");
        return;
      }
      showOffer(reply.offer);  // DHR-20, augmentations
      if (banner && reply.banner) banner.show(reply.banner);
      showMode(state.actor === 'player' && reply.mode === 'banner' && banner && reply.banner ? 'banner' : 'heraldic');
      if (state.actor === 'player') await loadFamily();  // DHR-49: whether there's a family to show
      drawWho();
      drawLayers();
      await drawGrid();
      await listDesigns();
    }

    // ---- DHR-20, augmentations: a canton earned in play, offered once on the player's own arms -------------------------
    function showOffer(offer) {
      state.offer = state.actor === 'player' && offer && offer.grant ? offer : null;
      $('offer').hidden = !state.offer;
      if (!state.offer) return;
      $('offer-text').textContent = state.offer.hold
        ? t("{0}: I'm its Thane. Add its canton to my arms?").replace('{0}', t(state.offer.hold))
        : t("I've taken a dragon's soul. Add the dragon's canton of honour to my arms?");
    }

    async function answerOffer(accept) {
      if (!state.offer || state.busy) return;
      state.busy = true;
      try {
        const before = state.arms;
        const reply = await mod.call('offer', { grant: state.offer.grant, accept });
        if (!reply || reply.error) return;
        if (accept && show(reply)) {
          state.history.push(before);
          if (state.history.length > 20) state.history.shift();
          drawLayers();
          await drawGrid();
        }
        showOffer(reply.offer);
      } finally {
        state.busy = false;
      }
    }

    // ---- saved designs (DHR-19): kept in the DLL's armory file, so every save sees the same list ------------------------
    const ARMORY_ERRORS = {
      full: "There's no room for more designs: delete one first.",
      missing: "I can't find that design any more.",
      name: 'Give the design a name first.',
    };
    function armoryError(reply) {
      say(ARMORY_ERRORS[reply && reply.error] || "I couldn't save the designs file.");
    }
    function drawDesigns(designs) {
      state.designs = designs;
      const list = $('designs');
      list.textContent = '';
      designs.forEach((d, i) => {
        const row = document.createElement('div');
        row.className = 'dher__design';
        const name = document.createElement('span');
        name.className = 'dher__design-name';
        name.textContent = d.name;
        name.title = d.blazon;
        row.append(name);
        for (const [what, label] of [['design-use', 'Use'], ['design-delete', 'Delete']]) {
          const b = document.createElement('button');
          b.type = 'button';
          b.className = 'dv-button';
          b.setAttribute('data-dher-act', what);
          b.setAttribute('data-name', d.name);
          b.setAttribute('data-meridian-id', what === 'design-use' ? 'dher-design-use-' + i : 'dher-design-delete-' + i);
          b.textContent = t(label);
          row.append(b);
        }
        list.append(row);
      });
    }
    async function listDesigns() {
      const reply = await mod.call('armory', { op: 'list' });
      drawDesigns(reply && Array.isArray(reply.designs) ? reply.designs : []);
    }
    async function saveDesign() {
      const field = $('design-name');
      const name = field.value.trim();
      if (!name || !state.arms) { say('Give the design a name first.'); return; }
      const taken = (state.designs || []).some((d) => d.name.toLowerCase() === name.toLowerCase());
      if (taken && !(await mod.confirm({ text: t('A design has that name. Save over it?'), yes: t('Save'), no: t('Cancel') }))) return;
      const reply = await mod.call('armory', { op: 'save', name, arms: state.arms });
      if (!reply || reply.error || !Array.isArray(reply.designs)) { armoryError(reply); return; }
      field.value = '';
      drawDesigns(reply.designs);
      say('Design saved.');
    }
    async function useDesign(name) {
      const reply = await mod.call('armory', { op: 'load', name });
      if (!reply || reply.error || !reply.arms) { armoryError(reply); return; }
      if (!(await mod.confirm({ text: t('Replace your arms with these?'), yes: t('Replace'), no: t('Cancel') }))) return;
      await switchMode('heraldic');
      await choose(reply.arms);
    }
    async function deleteDesign(name) {
      if (!(await mod.confirm({ text: t('Delete this design?'), yes: t('Delete'), no: t('Cancel') }))) return;
      const reply = await mod.call('armory', { op: 'delete', name });
      if (!reply || reply.error || !Array.isArray(reply.designs)) { armoryError(reply); return; }
      drawDesigns(reply.designs);
    }

    // ---- heraldic arms or the banner ------------------------------------------------------------------------------
    function showMode(mode) {
      state.mode = mode;
      $('heraldic').hidden = mode !== 'heraldic';
      $('banner').hidden = mode !== 'banner';
      $('family').hidden = mode !== 'family';
      for (const b of mod.root.querySelectorAll('[data-dher-mode]')) {
        b.setAttribute('aria-pressed', String(b.getAttribute('data-dher-mode') === mode));
        b.classList.toggle('is-active', b.getAttribute('data-dher-mode') === mode);
      }
      $('mode-note').textContent = mode === 'banner' ? t('A banner of your own design') : mode === 'family' ? t('Children bear my arms with a mark of cadency until I give them their own.') : '';
      if (state.actor !== 'player') drawWho();
      if (mode !== 'banner' && banner) banner.leave();
      // DHR-87: the heraldic view hidden: its grid and placing let go of the controller, as B would
      if (mode !== 'heraldic') {
        leavePaintPad();
        if (placing.pad) leavePlacing();
      }
    }

    // the switch is stored: other mods and DovahHub's Character tab show whichever is chosen
    async function switchMode(mode) {
      if (mode === state.mode) return;
      if (mode === 'family') {  // DHR-49: nothing is stored; the view is drawn fresh
        await loadFamily();
        showMode('family');
        return;
      }
      if (!banner) return;
      const reply = await mod.call('banner-mode', { mode });
      if (!reply || reply.error) return;
      if (reply.banner) banner.show(reply.banner);
      showMode(mode);
    }

    // ---- DHR-49: the family -----------------------------------------------------------------------------------------
    // The Family tab shows when DovahHub's Family lists someone, or (DHR-23) anyone besides me has arms in this save;
    // it's drawn again each time it's opened
    async function loadFamily() {
      if (!family) return;
      const reply = await mod.call('family', {});
      const any = family.show(reply);
      const tab = mod.root.querySelector('[data-dher-mode="family"]');
      if (tab) tab.hidden = !any || state.actor !== 'player';
      if (!any && state.mode === 'family') showMode('heraldic');
    }

    async function resetToFamily(key) {
      if (state.busy) return;
      const reply = await mod.call('family-reset', { actor: key });
      if (!reply || reply.error) return;
      if (key === state.actor && show(reply)) {
        state.history = [];
        drawWho();
        drawLayers();
        await drawGrid();
      }
      await loadFamily();
    }

    // every change goes to the DLL, which stores it and tells the other mods
    // ---- the blazon box (DHR-19) ---------------------------------------------------------------------------------------
    // Typing reads the blazon after a pause (or at Enter) and sets the arms as any choice does, so Undo takes them back.
    // While it is mine, the text stays as typed; any other change to the arms rewrites it. The first word the DLL can't
    // place is underlined (by a copy of the text behind the box), and the arms on screen stay the last good ones.
    const typing = { timer: 0, mine: false, blazon: '' };
    function showBlazon(text) {
      typing.blazon = text;
      const box = $('blazon');
      if (!(typing.mine && mod.root.ownerDocument.activeElement === box)) { box.value = text; mark(null); }
      fitBlazon();
    }
    function fitBlazon() {
      const box = $('blazon');
      box.style.height = 'auto';
      box.style.height = box.scrollHeight + 2 + 'px';
    }
    function mark(at, length) {
      const mirror = $('blazon-mirror');
      mirror.textContent = '';
      if (at == null) return;
      const chars = Array.from($('blazon').value);  // characters, as the DLL counts them
      mirror.append(chars.slice(0, at).join(''));
      const word = document.createElement('span');
      word.className = 'dher__unplaced';
      word.textContent = chars.slice(at, at + length).join('') || '\u00a0\u00a0\u00a0';  // at the end: a short gap
      mirror.append(word);
    }
    async function readBlazon() {
      clearTimeout(typing.timer);
      typing.timer = 0;
      const text = $('blazon').value;
      if (!text.trim() || !state.arms || state.arms.paint) return;
      const reply = await mod.call('parse', { text, shape: state.arms.shape });
      if ($('blazon').value !== text || state.arms.paint) return;  // another edit can supersede this reading
      if (!reply || reply.error || !reply.arms) {
        mark(reply && typeof reply.at === 'number' ? reply.at : 0, reply && typeof reply.length === 'number' ? reply.length : 0);
        say("I can't read the underlined word.");
        return;
      }
      mark(null);
      typing.mine = true;
      // DHR-50: a blazon says only the shield: what is round it stays as it was
      if (state.arms.achievement) reply.arms.achievement = state.arms.achievement;
      try { await choose(reply.arms); } finally { typing.mine = false; }
    }
    function wireBlazon() {
      const box = $('blazon');
      box.addEventListener('input', () => {
        fitBlazon();
        mark(null);
        clearTimeout(typing.timer);
        typing.timer = setTimeout(readBlazon, 700);
      });
      box.addEventListener('keydown', (event) => {
        if (event.key !== 'Enter') return;
        event.preventDefault();
        readBlazon();
      });
      // leaving the box: a blazon that reads well is written out in full again
      box.addEventListener('blur', () => { if (!typing.timer && !$('blazon-mirror').textContent) { box.value = typing.blazon; fitBlazon(); } });
    }

    // ---- married (DHR-21): my arms and my spouse's on one shield, to look at; any change shows mine again ----------------
    // ---- DHR-23: the shield and cape in 3D, through DovahHub's preview -----------------------------------------------
    const PREVIEWS = typeof mod.requestPreview === 'function' && typeof mod.showPreview === 'function';
    // a_which: 'worn' (the shield and cape, or tabard) or 'horse' (the barding, DHR-23); null for neither
    function show3d(on, a_which) {
      if (!on && state.stop3d) { state.stop3d(); state.stop3d = null; }
      state.shown3d = on ? a_which : null;
      $('preview3d').hidden = !on;
      $('arms').hidden = on;
      for (const [id, which] of [['preview3d-button', 'worn'], ['preview3d-horse', 'horse']]) {
        const b = $(id);
        b.hidden = !PREVIEWS;
        b.setAttribute('aria-pressed', String(on && a_which === which));
      }
    }
    async function toggle3d(a_which) {
      const was = state.shown3d;
      if (state.stop3d || !$('preview3d').hidden) { show3d(false); say(''); }
      if (was === a_which) return;
      if (state.busy) return;
      state.busy = true;
      try {
        const horse = a_which === 'horse';
        const reply = await mod.call('preview', horse ? { actor: state.actor, horse: true } : { actor: state.actor });
        if (reply && reply.wait) { say('Drawing the barding for the 3D view: press it again in a moment.'); return; }
        if (!reply || reply.error || !reply.spec) {
          say(horse ? "There's no barded horse to show for these arms yet: put the barding on a horse first." : "I can't show these arms in 3D for this person.");
          return;
        }
        const asked = await mod.requestPreview(reply.spec);
        if (!asked || asked.result !== 'Ok') { say("DovahHub couldn't make the 3D view just now."); return; }
        show3d(true, a_which);
        const frame = $('preview3d');
        // the shield is on the left arm: start from the front, turned a little towards it; the horse from its side,
        // where its arms are
        state.stop3d = mod.showPreview(frame, asked.handle, { yawDegrees: horse ? 90 : 25, onStatus: (s) => { if (s === 'Failed') say("DovahHub couldn't make the 3D view just now."); } });
        say('');
      } finally {
        state.busy = false;
      }
    }

    function showImpaled(on) {
      state.impaled = on;
      const b = $('impaled');
      b.hidden = !(state.spouse && state.actor === 'player');
      b.setAttribute('aria-pressed', String(on));
    }
    async function toggleImpaled() {
      if (state.impaled) {
        $('arms').innerHTML = state.svg;
        showImpaled(false);
        say('');
        return;
      }
      const reply = await mod.call('impaled', {});
      if (!reply || reply.error || !reply.svg) return;
      if (placing.pad) leavePlacing();
      $('arms').innerHTML = reply.svg;
      showImpaled(true);
      $('message').textContent = reply.blazon;  // heraldic English, as the blazon always is
    }

    async function choose(arms) {
      if (state.busy || !state.arms) return;
      state.busy = true;
      try {
        const before = state.arms;
        const reply = await mod.call('set', { actor: state.actor, arms });
        if (show(reply)) {
          state.history.push(before);
          if (state.history.length > 20) state.history.shift();
          say('');
          drawLayers();
          await drawGrid();
        } else if (reply && reply.error === 'locked') {
          // DHR-20: typed, pasted or saved arms with a part not earned yet
          const ids = (arms.charges || []).flatMap((g) => [g.id, g.holding && g.holding.id]).concat([achOf(arms).crest && achOf(arms).crest.id]);
          const posed = (arms.charges || []).some((g) => g.id === 'horseRampant' && g.posture && g.posture !== 'rampant');
          const charge = ids.map((id) => CHARGE_GRANTS[id]).find(Boolean) || (posed ? 'foal' : null);
          say(earnHint(charge || (arms.thane ? 'thane-' + arms.thane : 'dragon')));  // a canton of honour: the dragon's
        } else if (arms.paint) say("That change couldn't be made.");
      } finally {
        state.busy = false;
      }
    }

    function layersFor(a) {
      return LAYERS.filter((l) => (!a.paint || l.id === 'paint' || ACHIEVEMENT_LAYERS.includes(l.id)) && (!l.when || l.when(a)));
    }

    function drawLayers() {
      quarterAllowed = state.actor === 'player';  // DHR-99
      const list = layersFor(state.arms);
      if (!list.some((l) => l.id === state.layer)) state.layer = list[0].id;
      const host = $('layers');
      host.innerHTML = '';
      for (const layer of list) {
        const b = document.createElement('button');
        b.type = 'button';
        b.className = 'dv-tab' + (layer.id === state.layer ? ' is-active' : '');
        b.setAttribute('data-layer', layer.id);
        // DovahHub's pad keeps its highlight on a rebuilt button only by this id
        b.setAttribute('data-meridian-id', 'dher-layer-' + layer.id);
        b.setAttribute('aria-pressed', String(layer.id === state.layer));
        b.textContent = t(layer.label);
        b.addEventListener('click', () => { state.layer = layer.id; drawLayers(); drawGrid(); });
        host.appendChild(b);
      }
      const current = LAYERS.find((l) => l.id === state.layer);
      $('keep').setAttribute('aria-checked', String(!!state.locks[current.lock]));
      // DHR-50: a roll never changes what is round the shield, so there is nothing to keep
      $('keep').parentElement.hidden = !current.lock || current.lock === 'achievement';
      $('roll').hidden = !!state.arms.paint || current.id === 'paint';
    }

    // DHR-50: the big view: the whole achievement while one of its layers is open (its motto written on the scroll), else
    // the shield as the last reply drew it
    async function drawBig() {
      const box = $('arms');
      const on = ACHIEVEMENT_LAYERS.includes(state.layer) && state.mode === 'heraldic';
      $('motto-row').hidden = !on;
      if (!on) {
        if (box.classList.contains('is-achievement')) {
          box.classList.remove('is-achievement');
          box.innerHTML = state.svg || '';
        }
        return;
      }
      const motto = $('motto');
      if (document.activeElement !== motto) motto.value = achOf(state.arms).motto;
      const ticket = ++state.big;
      const reply = await mod.call('render', { specs: [state.arms], first: 0, view: 'achievement' });
      if (ticket !== state.big || !reply || !Array.isArray(reply.svgs) || !ACHIEVEMENT_LAYERS.includes(state.layer)) return;
      box.classList.add('is-achievement');
      box.innerHTML = reply.svgs[0] || '';
      const words = achOf(state.arms).motto;
      if (words) {
        const p = document.createElement('p');
        p.className = 'dher__motto';
        p.textContent = words;  // the player's own words, as typed
        // in the drawing's own ink: the scroll's outline (heraldry, not the UI's theme)
        const scroll = box.querySelector('[data-motto]');
        if (scroll && scroll.getAttribute('stroke')) p.style.color = scroll.getAttribute('stroke');
        box.appendChild(p);
      }
    }

    // the motto, set a moment after typing stops (or at Enter), as any choice is, so Undo takes it back
    const mottoTyping = { timer: 0 };
    function mottoChanged(now) {
      clearTimeout(mottoTyping.timer);
      const run = async () => {
        if (!state.arms) return;
        const words = $('motto').value;
        if (words === achOf(state.arms).motto) return;
        const b = copy(state.arms);
        ach(b).motto = words;
        await choose(b);
      };
      if (now) run(); else mottoTyping.timer = setTimeout(run, 700);
    }
    $('motto').addEventListener('input', () => mottoChanged(false));
    $('motto').addEventListener('keydown', (event) => { if (event.key === 'Enter') mottoChanged(true); });

    // the layer's options, drawn by the DLL in batches that fit one reply
    // ---- DHR-23: drawing a charge of my own ---------------------------------------------------------------------------
    // 32 x 32 cells, row by row from the top; as hex, eight cells a byte, the leftmost in the highest bit (Drawn.h)
    const SIDE = 32;
    const toHex = (cells) => {
      let hex = '';
      for (let i = 0; i < cells.length; i += 8) {
        let byte = 0;
        for (let k = 0; k < 8; ++k) byte = (byte << 1) | (cells[i + k] ? 1 : 0);
        hex += byte.toString(16).padStart(2, '0');
      }
      return hex;
    };
    const fromHex = (hex) => {
      const cells = new Array(SIDE * SIDE).fill(false);
      if (typeof hex !== 'string' || hex.length !== SIDE * SIDE / 4) return cells;
      for (let i = 0; i < cells.length; ++i) cells[i] = ((parseInt(hex.substr(Math.floor(i / 8) * 2, 2), 16) >> (7 - i % 8)) & 1) === 1;
      return cells;
    };

    // DHR-97: the mirror and the fill tool, a row of two chips for either grid (none while GRID_TOOLS is off)
    function gridTools(parent, draft, key) {
      if (!GRID_TOOLS) return;
      const row = document.createElement('div');
      row.classList.add('dher__paint-tools', 'dher__grid-tools');
      row.setAttribute('role', 'group');
      for (const [id, label, on, flip] of [
        ['mirror', 'Mirror', () => draft.mirror, () => { draft.mirror = !draft.mirror; }],
        ['fill', 'Fill', () => draft.tool === 'fill', () => { draft.tool = draft.tool === 'fill' ? 'brush' : 'fill'; }]]) {
        const button = document.createElement('button');
        button.type = 'button';
        button.className = 'dv-chip';
        button.textContent = t(label);
        button.setAttribute('aria-pressed', String(on()));
        button.setAttribute('data-meridian-id', 'dher-' + key + '-' + id);
        button.addEventListener('click', () => {
          flip();
          button.setAttribute('aria-pressed', String(on()));
        });
        row.appendChild(button);
      }
      parent.appendChild(row);
    }

    function drawEditor(grid) {
      const g = group(state.arms, 'field');
      // DHR-97: the same draft as the Custom grid's, two colours, with its own undo
      if (!state.drawing) state.drawing = drawDraft(g && g.id === 'drawn' ? fromHex(g.drawn) : new Array(SIDE * SIDE).fill(false), SIDE);
      const draft = state.drawing;
      const cells = draft.cells;
      grid.innerHTML = '';
      // one block across the options grid: the board, its buttons and the note
      const wrap = document.createElement('div');
      wrap.className = 'dher__draw-wrap';
      grid.appendChild(wrap);
      const board = document.createElement('div');
      board.className = 'dher__draw';
      board.tabIndex = 0;
      board.setAttribute('role', 'grid');
      board.setAttribute('aria-label', t('Draw a charge'));
      board.setAttribute('data-meridian-id', 'dher-draw-board');
      for (let i = 0; i < cells.length; ++i) {
        const cell = document.createElement('span');
        cell.className = 'dher__draw-cell' + (cells[i] ? ' is-on' : '');
        cell.dataset.i = String(i);
        board.appendChild(cell);
      }
      let painting = null, last = -1, undoButton = null;
      const show = (changed) => { for (const i of changed) board.children[i].classList.toggle('is-on', cells[i] === 1); };
      // every cell on the straight line from the last one painted, so a quick stroke leaves no gaps
      const stroke = (to, on) => {
        strokeCells(SIDE, last, to, (i) => show(gridSet(draft, i, on)));
        last = to;
      };
      const mark = () => {
        for (const c of board.querySelectorAll('.is-cursor')) c.classList.remove('is-cursor');
        board.children[draft.cursor].classList.add('is-cursor');
      };
      const canUndo = () => { if (undoButton) undoButton.disabled = !draft.undo.length; };
      // a move from the controller or the keyboard, shown
      const apply = (result) => {
        if (!result) return false;
        if (result === 'cell') show([draft.cursor]);
        else if (result === 'cells') show(cells.keys());
        canUndo();
        mark();
        return true;
      };
      board.addEventListener('pointerdown', (event) => {
        const cell = event.target.closest('.dher__draw-cell');
        if (!cell) return;
        const i = Number(cell.dataset.i);
        paintRemember(draft);
        canUndo();
        if (draft.tool === 'fill') {
          show(gridFlood(draft, i, cells[i] ? 0 : 1));
          return;
        }
        painting = cells[i] ? 0 : 1;
        last = -1;
        stroke(i, painting);
        board.setPointerCapture(event.pointerId);
      });
      board.addEventListener('pointermove', (event) => {
        if (painting === null) return;
        const cell = document.elementFromPoint(event.clientX, event.clientY);
        if (cell && cell.classList && cell.classList.contains('dher__draw-cell') && board.contains(cell)) stroke(Number(cell.dataset.i), painting);
      });
      const stop = (event) => {
        // the end of a stroke counts too, where a move didn't reach it
        if (painting !== null && event && event.type === 'pointerup') {
          const cell = document.elementFromPoint(event.clientX, event.clientY);
          if (cell && cell.classList && cell.classList.contains('dher__draw-cell') && board.contains(cell)) stroke(Number(cell.dataset.i), painting);
        }
        painting = null;
        last = -1;
      };
      board.addEventListener('pointerup', stop);
      board.addEventListener('pointercancel', stop);
      // the keys, as on the Custom grid: the arrows, Space or Enter turns the cell over, Delete clears it, Ctrl+Z undoes
      board.addEventListener('keydown', (event) => {
        const move = paintKey(event);
        if (!move || !apply(paintAction(draft, move))) return;
        event.preventDefault();
        event.stopPropagation();
      });
      board.addEventListener('focus', mark);
      // DHR-87: A on the board gives the controller to the drawing, as the Custom grid does (DHR-69); B gives it back.
      // DHR-97: its moves are the Custom grid's (paintAction): A turns a cell over, X clears it, Y undoes.
      const enterPad = () => {
        const input = root.MeridianInput;
        if (state.paintPad || !input || typeof input.attachNavigation !== 'function') return;
        board.classList.add('is-active');
        state.paintPad = input.attachNavigation({ root: board, initialFocus: board,
          onBack: () => { leavePaintPad(); board.focus(); return true; }, onAction: (event) => apply(paintAction(draft, event)) });
      };
      board.addEventListener('click', (event) => { if (event.detail === 0) enterPad(); });
      wrap.appendChild(board);
      const acts = document.createElement('div');
      acts.className = 'dher__draw-acts';
      for (const [act, label] of [['draw-use', 'Use as my charge'], ['draw-clear', 'Clear']]) {
        const b = document.createElement('button');
        b.type = 'button';
        b.className = 'dv-button';
        b.setAttribute('data-dher-act', act);
        b.setAttribute('data-meridian-id', 'dher-' + act);
        const span = document.createElement('span');
        span.textContent = t(label);
        b.appendChild(span);
        acts.appendChild(b);
      }
      undoButton = document.createElement('button');
      undoButton.type = 'button';
      undoButton.className = 'dv-button';
      undoButton.setAttribute('data-meridian-id', 'dher-draw-undo');
      const undoWords = document.createElement('span');
      undoWords.textContent = t('Undo');
      undoButton.appendChild(undoWords);
      undoButton.addEventListener('click', () => {
        if (paintUndo(draft)) show(cells.keys());
        canUndo();
      });
      acts.insertBefore(undoButton, acts.lastElementChild);
      canUndo();
      wrap.appendChild(acts);
      gridTools(wrap, draft, 'draw');
      for (const words of ['Click or drag to fill cells, or use the arrows and Space. The drawing is traced into a smooth shape.',
        'With the controller, press A on the grid. Then A fills or clears a cell, X clears it, Y undoes, and B goes back.']) {
        const note = document.createElement('p');
        note.className = 'hearth-detail-note';
        note.textContent = t(words);
        wrap.appendChild(note);
      }
      mark();
    }

    async function useDrawing() {
      const cells = state.drawing ? state.drawing.cells : [];
      if (!cells.some(Boolean)) { say("Draw something first: at least one cell."); return; }
      const b = copy(state.arms);
      const g = group(b, 'field');
      b.charges = (b.charges || []).filter((x) => (x.place || 'field') !== 'field');
      b.charges.unshift(Object.assign({ arrangement: 'single', count: 1, place: 'field', tincture: contrast(b) }, g || {}, { id: 'drawn', drawn: toHex(cells) }));
      await choose(tidy(b));
    }

    function drawPaintEditor(grid, palette) {
      const { shapes, colours, side } = palette;
      const arms = state.arms;
      const draft = state.paintDraft || (state.paintDraft = paintDraft(arms, side));
      const add = (parent, tag, cls, words) => {
        const el = document.createElement(tag);
        if (cls) el.className = cls;
        if (words) el.textContent = t(words);
        parent.appendChild(el);
        return el;
      };
      const wrap = add(grid, 'div', 'dher__draw-wrap');
      // DHR-69: the shape, the background and the brush as rows of buttons, as every other choice on the tab, so the
      // controller reaches them; a colour's button shows the colour, named in its tooltip
      const chooser = (key, label, options, value, pick, swatch) => {
        const row = add(wrap, 'div', 'dher__paint-row');
        add(row, 'span', 'hearth-detail-label', label);
        const group = add(row, 'div', 'dher__paint-tools');
        group.setAttribute('role', 'group');
        group.setAttribute('aria-label', t(label));
        const buttons = options.map(([id, name], i) => {
          const colour = swatch ? swatch(i) : null;
          const button = add(group, 'button', 'dv-chip', colour ? '' : name);
          button.type = 'button';
          button.title = t(name);
          button.setAttribute('aria-label', t(name));
          button.setAttribute('aria-pressed', String(id === value));
          button.setAttribute('data-meridian-id', 'dher-paint-' + key + '-' + i);
          if (colour) {
            button.classList.add('dher__paint-swatch');
            button.style.setProperty('--dher-paint-colour', colour);
          }
          button.addEventListener('click', () => {
            for (const other of buttons) other.setAttribute('aria-pressed', String(other === button));
            pick(id);
          });
          return button;
        });
        return buttons;
      };
      chooser('shape', 'Shape', SHAPES, draft.shape, (shape) => { draft.shape = shape; fitShield(); });
      chooser('background', 'Background', TINCTURES.map(([, name], i) => [i, name]), draft.background, (i) => {
        draft.background = i;
        refreshCells();
      }, (i) => colours[i]);
      const brushes = chooser('colour', 'Colour', ['Eraser', ...TINCTURES.map(([, name]) => name)].map((name, i) => [i, name]), draft.brush,
        (i) => { draft.brush = i; }, (i) => (i ? colours[i - 1] : null));
      const showBrush = () => brushes.forEach((b, i) => b.setAttribute('aria-pressed', String(i === draft.brush)));

      const board = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
      board.setAttribute('class', 'dher__paint-board');
      board.setAttribute('viewBox', '0 0 200 240');
      board.setAttribute('tabindex', '0');
      board.setAttribute('aria-label', t('Draw your shield'));
      board.setAttribute('data-meridian-id', 'dher-paint-board');
      board.innerHTML = `<defs><clipPath id="dher-paint-clip"><path data-paint-clip=""/></clipPath>
        <pattern id="dher-paint-lines" width="1" height="1" patternUnits="userSpaceOnUse">
          <path d="M0 1V0H1" fill="none" stroke="white" stroke-opacity=".26" stroke-width=".08"/>
        </pattern></defs><g clip-path="url(#dher-paint-clip)"><g data-paint-grid>
          <g shape-rendering="crispEdges">${Array.from(draft.cells, (_, i) => `<rect x="${i % side}" y="${Math.floor(i / side)}" width="1" height="1"/>`).join('')}</g>
          <rect width="${side}" height="${side}" fill="url(#dher-paint-lines)"/>
          <rect class="dher__paint-cursor" width="1" height="1" fill="none"/>
        </g></g><path class="dher__paint-outline" fill="transparent"/>`;
      wrap.appendChild(board);
      const clip = board.querySelector('[data-paint-clip]');
      const outline = board.querySelector('.dher__paint-outline');
      const tiles = board.querySelector('[data-paint-grid]');
      const tile = tiles.firstElementChild.children;
      const marker = board.querySelector('.dher__paint-cursor');
      let pointer = null, last = -1;
      const mark = () => {
        marker.setAttribute('x', draft.cursor % side);
        marker.setAttribute('y', Math.floor(draft.cursor / side));
      };
      const fill = (i) => tile[i].setAttribute('fill', colours[draft.cells[i] ? draft.cells[i] - 1 : draft.background]);
      const refreshCells = () => draft.cells.forEach((_, i) => fill(i));
      const fitShield = () => {
        const { path, box: [x, y, w, h] } = shapes[draft.shape];
        clip.setAttribute('d', path);
        outline.setAttribute('d', path);
        tiles.setAttribute('transform', `translate(${x} ${y}) scale(${w / side} ${h / side})`);
      };
      // DHR-97: with the mirror on, the twin too
      const brushAt = (i) => { for (const at of gridSet(draft, i, draft.brush)) fill(at); };
      const cellAt = (event) => {
        const rect = board.getBoundingClientRect();
        const [x, y, w, h] = shapes[draft.shape].box;
        const col = Math.floor(((event.clientX - rect.left) * 200 / rect.width - x) * side / w);
        const row = Math.floor(((event.clientY - rect.top) * 240 / rect.height - y) * side / h);
        return col < 0 || row < 0 || col >= side || row >= side ? -1 : row * side + col;
      };
      const strokeAt = (event) => {
        const next = cellAt(event);
        if (next < 0) { last = -1; return; }
        strokeCells(side, last, next, brushAt);
        last = next;
      };

      const acts = add(wrap, 'div', 'dher__draw-acts');
      const action = (key, label, click) => {
        const button = add(acts, 'button', 'dv-button', label);
        button.type = 'button';
        button.setAttribute('data-meridian-id', 'dher-paint-' + key);
        button.addEventListener('click', click);
        return button;
      };
      action('use', 'Use this design', async () => {
        leavePaintPad();
        await choose({
          ...(arms.paint ? arms : { v: arms.v, achievement: arms.achievement, cadency: arms.cadency }),
          shape: draft.shape, field: { division: 'plain', tinctures: [TINCTURES[draft.background][0]] }, paint: paintHex(draft.cells),
        });
      }).classList.add('dv-button--primary');
      const undoStroke = action('undo', 'Undo', () => {
        if (paintUndo(draft)) refreshCells();
        undoStroke.disabled = !draft.undo.length;
      });
      undoStroke.disabled = !draft.undo.length;
      const remember = () => {
        paintRemember(draft);
        undoStroke.disabled = false;
      };
      action('clear', 'Clear', () => { remember(); draft.cells.fill(0); refreshCells(); });
      action('cancel', 'Cancel', () => { leavePaintPad(); state.paintDraft = null; state.layer = arms.paint ? 'paint' : 'shape'; drawLayers(); drawGrid(); });
      if (arms.paint) action('standard', 'Heraldic editor', async () => {
        if (await mod.confirm({ text: t('Replace the drawing with a plain shield?'), yes: t('Replace'), no: t('Cancel') })) {
          if (state.arms !== arms) return;
          const plain = copy(arms);
          delete plain.paint;
          state.layer = 'shape';
          await choose(plain);
        }
      });
      gridTools(wrap, draft, 'paint');
      add(wrap, 'p', 'hearth-detail-note', 'Drag to paint. Use the arrows and Space to paint with the keyboard.');
      add(wrap, 'p', 'hearth-detail-note', 'With the controller, press A on the shield. Then A paints, X erases, Y undoes the last stroke, LB and RB change the colour, and B goes back.');
      fitShield();
      refreshCells();
      mark();
      // Down from the Custom part goes to its first row
      mod.root.querySelector('[data-layer="paint"]').setAttribute('data-meridian-down', 'dher-paint-shape-' + Math.max(0, SHAPES.findIndex(([id]) => id === draft.shape)));

      // a move from the controller or the keyboard, shown
      const apply = (result) => {
        if (!result) return false;
        if (result === 'cell') fill(draft.cursor);
        else if (result === 'cells') refreshCells();
        else if (result === 'brush') showBrush();
        undoStroke.disabled = !draft.undo.length;
        mark();
        return true;
      };
      // DHR-69: A on the shield gives the controller to the grid (as the banner editor's drawing); B gives it back
      const enterPad = () => {
        const input = root.MeridianInput;
        if (state.paintPad || !input || typeof input.attachNavigation !== 'function') return;
        board.classList.add('is-active');
        state.paintPad = input.attachNavigation({ root: board, initialFocus: board,
          onBack: () => { leavePaintPad(); board.focus(); return true; }, onAction: (event) => apply(paintAction(draft, event)) });
      };
      board.addEventListener('click', (event) => { if (event.detail === 0) enterPad(); });

      board.addEventListener('pointerdown', (event) => {
        if (pointer !== null || event.button !== 0 || event.target !== outline) return;
        if (draft.tool === 'fill') {  // DHR-97: a click floods
          const at = cellAt(event);
          if (at < 0) return;
          const before = draft.cells.slice();
          const changed = gridFlood(draft, at, draft.brush);
          if (!changed.length) return;
          paintRemember(draft, before);
          undoStroke.disabled = false;
          for (const i of changed) fill(i);
          return;
        }
        pointer = event.pointerId;
        last = -1;
        remember();
        board.setPointerCapture(pointer);
        strokeAt(event);
      });
      board.addEventListener('pointermove', (event) => { if (event.pointerId === pointer) strokeAt(event); });
      const stop = (event) => {
        if (event.pointerId !== pointer) return;
        if (event.type === 'pointerup') strokeAt(event);
        pointer = null;
      };
      for (const event of ['pointerup', 'pointercancel', 'lostpointercapture']) board.addEventListener(event, stop);
      board.addEventListener('keydown', (event) => {
        const move = paintKey(event);
        if (!move || !apply(paintAction(draft, move))) return;
        event.preventDefault();
        event.stopPropagation();
      });
    }

    // the controller back from the Custom grid, when it has it
    function leavePaintPad() {
      if (!state.paintPad) return;
      state.paintPad();
      state.paintPad = null;
      for (const board of mod.root.querySelectorAll('.dher__paint-board, .dher__draw')) board.classList.remove('is-active');
    }

    async function drawGrid() {
      leavePaintPad();  // DHR-69: the grid is drawn again
      drawBig();
      const layer = LAYERS.find((l) => l.id === state.layer);
      if (layer.id === 'paint') {
        const ticket = ++state.grid;
        const grid = $('grid');
        $('greyed').hidden = $('earn').hidden = true;
        grid.innerHTML = '';
        const palette = await mod.call('paint-editor', {});
        if (ticket !== state.grid) return;
        if (palette && palette.shapes && palette.colours) drawPaintEditor(grid, palette);
        else say("That change couldn't be made.");
        return;
      }
      // DHR-23: the drawing grid in place of the options
      if (layer.editor) {
        ++state.grid;
        drawEditor($('grid'));
        $('greyed').hidden = true;
        $('earn').hidden = true;
        return;
      }
      // DHR-99: the coats to quarter with, asked for each time (a design saved or the spouse's arms changed meanwhile)
      if (layer.id === 'quarter') {
        const coats = await mod.call('quarter-coats', {});
        if (coats && !coats.error) quarterCoats = { spouse: coats.spouse || null, designs: Array.isArray(coats.designs) ? coats.designs : [] };
        if (state.layer !== 'quarter') return;
      }
      const options = layer.options(state.arms);
      const ticket = ++state.grid;
      const grid = $('grid');
      const now = canon(tidy(copy(state.arms)));
      const specs = options.map((o) => o[1]);
      const svgs = [], problems = [];
      let first = 0;
      do {
        const reply = await mod.call('render', CLOSE_UP[layer.id] ? { specs, first, view: CLOSE_UP[layer.id] } : { specs, first });
        if (!reply || reply.error || !Array.isArray(reply.svgs)) break;
        svgs.push(...reply.svgs);
        problems.push(...(reply.problems || []));
        if (!reply.more || reply.next <= first) break;
        first = reply.next;
      } while (first < specs.length);
      if (ticket !== state.grid) return;  // a newer grid was asked for meanwhile
      grid.innerHTML = '';
      let greyed = false;
      const earn = new Set();
      options.forEach(([label, arms], i) => {
        const b = document.createElement('button');
        b.type = 'button';
        b.className = 'dher__option';
        // greyed only when the option itself would break the rule: a problem the arms don't have already
        // with the rule on, an option that would add a break is greyed and can't be picked; with it off, anything goes
        const codes = problems[i] || [];
        const bad = state.rule && codes.some((p) => !p.startsWith('locked:') && !state.problems.includes(p));
        // DHR-20: a part not earned yet, unless these arms bear it already, whatever the rule
        const locked = codes.filter((p) => p.startsWith('locked:') && !(state.locked || []).includes(p.slice(7))).map((p) => p.slice(7));
        if (bad) greyed = true;
        for (const g of locked) earn.add(g);
        if (bad || locked.length) { b.classList.add('is-greyed'); b.disabled = true; }
        if (locked.length) b.title = locked.map(earnHint).filter(Boolean).join(' ');  // DHR-68: which deed opens it
        b.setAttribute('aria-pressed', String(canon(tidy(copy(arms))) === now || sameChoice(layer, arms)));
        b.setAttribute('data-meridian-id', 'dher-option-' + layer.id + '-' + i);
        b.innerHTML = svgs[i] || '';
        const caption = document.createElement('span');
        caption.textContent = t(label);
        b.appendChild(caption);
        b.addEventListener('click', () => choose(arms));
        grid.appendChild(b);
      });
      $('greyed').hidden = !greyed;
      const hints = [...new Set([...earn].map(earnHint).filter(Boolean))];  // DHR-68: each Thane's canton names its hold
      $('earn').textContent = hints.join(' ');
      $('earn').hidden = !hints.length;
      // Down from the part buttons goes to the grid's chosen option. DovahHub's pad keeps Up and Down in their column,
      // and most part buttons stand right of a short row of options, where Down found nothing.
      const target = grid.querySelector('.dher__option[aria-pressed="true"]:not(:disabled)') || grid.querySelector('.dher__option:not(:disabled)');
      $('layers').querySelectorAll('[data-layer]').forEach((b) => {
        if (target) b.setAttribute('data-meridian-down', target.getAttribute('data-meridian-id'));
        else b.removeAttribute('data-meridian-down');
      });
    }

    // whether an option is what the arms have now, compared on the part the layer changes
    function sameChoice(layer, arms) {
      const a = state.arms;
      switch (layer.id) {
        case 'shape': return arms.shape === a.shape;
        case 'quarter': return canon(arms.marshal || null) === canon(a.marshal || null);  // DHR-99
        case 'field': return arms.field.division === a.field.division;
        case 'colour1': return arms.field.tinctures[0] === a.field.tinctures[0];
        case 'colour2': return arms.field.tinctures[1] === a.field.tinctures[1];
        case 'fieldLine': return (arms.field.line || 'straight') === (a.field.line || 'straight');
        case 'ordinaryLine': return !!main(arms) && !!main(a) && (main(arms).line || 'straight') === (main(a).line || 'straight');
        case 'chiefLine': return !!ordinary(arms, 'chief') && !!ordinary(a, 'chief') && (ordinary(arms, 'chief').line || 'straight') === (ordinary(a, 'chief').line || 'straight');
        default: return false;
      }
    }

    // ---- charges placed by hand (DHR-40) ---------------------------------------------------------------------------
    // The DLL draws each charge of the main view as <g data-spot="F0" transform="translate(x y)"> (F on the field, C on
    // the chief). A drag, the wheel or the controller moves that group live, then the change goes to the DLL as the
    // group's "placed" list: a nudge from the arrangement's place for each charge, which the blazon doesn't mention.
    const placing = { key: null, drag: null, live: {}, origins: {}, settle: null, pad: null, repeats: 0, fine: false };

    function spotGroups(key) { return [...$('arms').querySelectorAll(`[data-spot="${key}"]`)]; }
    function spotKeys() { return [...new Set([...$('arms').querySelectorAll('[data-spot]')].map((g) => g.getAttribute('data-spot')))]; }
    function chargeGroup(arms, key) {
      const where = key[0] === 'C' ? 'onChief' : 'field';
      return (arms.charges || []).find((c) => (c.place || 'field') === where);
    }
    function isPlaced(arms) { return (arms.charges || []).some((c) => Array.isArray(c.placed) && c.placed.length); }

    // the group's translate as the DLL drew it (kept until it draws again: the live moves rewrite the attribute)
    function origin(key) {
      if (placing.origins[key]) return placing.origins[key];
      const g = spotGroups(key)[0];
      const m = g && /translate\(([-\d.]+)[ ,]+([-\d.]+)\)/.exec(g.getAttribute('transform') || '');
      return m ? (placing.origins[key] = { x: Number(m[1]), y: Number(m[2]) }) : null;
    }

    // a pending nudge shown at once: dx, dy in shield units, k the size factor
    function liveSpot(key) {
      const o = origin(key);
      const d = placing.live[key];
      if (!o || !d) return;
      for (const g of spotGroups(key)) g.setAttribute('transform', `translate(${o.x + d.dx} ${o.y + d.dy})${d.k !== 1 ? ` scale(${d.k})` : ''}`);
      boxSpot();
    }

    function nudgeSpot(key, dx, dy, k) {
      const d = placing.live[key] || (placing.live[key] = { dx: 0, dy: 0, k: 1 });
      d.dx += dx;
      d.dy += dy;
      d.k *= k;
      liveSpot(key);
    }

    // the arms with the live nudges added to their placements, rounded and clamped as the DLL keeps them
    function withLive(arms) {
      const out = copy(arms);
      for (const [key, d] of Object.entries(placing.live)) {
        const g = chargeGroup(out, key);
        if (!g) continue;
        const n = g.count || 1;
        if (!Array.isArray(g.placed) || g.placed.length !== n) g.placed = Array.from({ length: n }, () => ({ x: 0, y: 0, size: 100 }));
        const p = g.placed[Number(key.slice(1))];
        if (!p) continue;
        p.x = Math.max(-120, Math.min(120, Math.round(p.x + d.dx)));
        p.y = Math.max(-120, Math.min(120, Math.round(p.y + d.dy)));
        p.size = Math.max(25, Math.min(250, Math.round(p.size * d.k)));
      }
      return out;
    }

    async function commitPlacing() {
      clearTimeout(placing.settle);
      placing.settle = null;
      if (!Object.keys(placing.live).length || !state.arms) return;
      const arms = withLive(state.arms);
      placing.live = {};
      await choose(arms);
    }
    function settleSoon() {
      clearTimeout(placing.settle);
      placing.settle = setTimeout(commitPlacing, 300);
    }

    // the dashed box round the charge the controller has
    function boxSpot() {
      const box = $('pick');
      const groups = placing.pad && placing.key ? spotGroups(placing.key) : [];
      if (!groups.length) { box.hidden = true; return; }
      const stage = $('stage').getBoundingClientRect();
      const r = groups[groups.length - 1].getBoundingClientRect();
      box.hidden = false;
      box.style.left = r.left - stage.left - 3 + 'px';
      box.style.top = r.top - stage.top - 3 + 'px';
      box.style.width = r.width + 6 + 'px';
      box.style.height = r.height + 6 + 'px';
    }

    function showPlacing() {
      const keys = spotKeys();
      $('place').hidden = !keys.length;
      $('unplace').hidden = !isPlaced(state.arms);
      if (placing.pad && !keys.includes(placing.key)) placing.key = keys[0] || null;
      for (const key of Object.keys(placing.live)) liveSpot(key);
      boxSpot();
    }

    function toShield(event) {
      const svg = $('arms').querySelector('svg');
      const r = svg ? svg.getBoundingClientRect() : { left: 0, top: 0, width: 200, height: 240 };
      return { x: ((event.clientX - r.left) / r.width) * 200, y: ((event.clientY - r.top) / r.height) * 240 };
    }

    function wirePlacing() {
      const stage = $('stage');
      stage.addEventListener('pointerdown', (event) => {
        const g = event.target.closest && event.target.closest('[data-spot]');
        if (!g || event.button === 2 || state.busy) return;
        placing.key = g.getAttribute('data-spot');
        placing.drag = { id: event.pointerId, at: toShield(event) };
        if (stage.setPointerCapture) try { stage.setPointerCapture(event.pointerId); } catch (e) { /* no capture here */ }
        event.preventDefault();
      });
      stage.addEventListener('pointermove', (event) => {
        if (!placing.drag || placing.drag.id !== event.pointerId) return;
        const p = toShield(event);
        nudgeSpot(placing.key, p.x - placing.drag.at.x, p.y - placing.drag.at.y, 1);
        placing.drag.at = p;
      });
      const end = (event) => {
        if (!placing.drag || placing.drag.id !== event.pointerId) return;
        placing.drag = null;
        commitPlacing();
      };
      stage.addEventListener('pointerup', end);
      stage.addEventListener('pointercancel', end);
      stage.addEventListener('wheel', (event) => {
        const g = event.target.closest && event.target.closest('[data-spot]');
        if (!g) return;
        event.preventDefault();
        placing.key = g.getAttribute('data-spot');
        nudgeSpot(placing.key, 0, 0, event.deltaY < 0 ? 1.05 : 1 / 1.05);
        settleSoon();
      }, { passive: false });
    }

    // the controller on the arms: Move the charges takes it there; B (or A) gives it back
    function enterPlacing() {
      const input = root.MeridianInput;
      const keys = spotKeys();
      if (!keys.length || placing.pad) return;
      placing.key = keys.includes(placing.key) ? placing.key : keys[0];
      $('stage').classList.add('is-active');
      // the controller's keys in place of the buttons, which it can't reach meanwhile
      $('actions').hidden = true;
      $('place-note').hidden = true;
      $('place-pad').hidden = false;
      if (input && typeof input.attachNavigation === 'function') {
        placing.pad = input.attachNavigation({ root: $('stage'), initialFocus: $('stage'), onBack: () => { leavePlacing(); return true; }, onAction: padPlacing });
      } else {
        placing.pad = () => {};
      }
      boxSpot();
    }
    function leavePlacing() {
      commitPlacing();
      if (placing.pad) { placing.pad(); placing.pad = null; }
      $('stage').classList.remove('is-active');
      $('actions').hidden = false;
      $('place-note').hidden = false;
      $('place-pad').hidden = true;
      boxSpot();
      const button = $('place');
      if (button) button.focus();
    }
    function padPlacing(event) {
      if (event.control === 'leftTrigger') { placing.fine = event.phase !== 'release'; return true; }
      const keys = spotKeys();
      if (!keys.length) return false;
      const dirs = { left: [-1, 0], right: [1, 0], up: [0, -1], down: [0, 1] };
      if (dirs[event.action] && (event.phase === 'press' || event.phase === 'repeat')) {
        placing.repeats = event.phase === 'press' ? 0 : placing.repeats + 1;
        const step = placing.fine ? 0.5 : Math.min(6, 1 + placing.repeats * 0.5);
        nudgeSpot(placing.key, dirs[event.action][0] * step, dirs[event.action][1] * step, 1);
        settleSoon();
        return true;
      }
      if (event.control === 'rightStick' && event.phase === 'change') {
        if (Math.abs(event.y) > Math.abs(event.x)) {
          nudgeSpot(placing.key, 0, 0, 1 + event.y * (event.dt || 0.016) * (placing.fine ? 0.3 : 1));  // as the banner editor: up grows
          settleSoon();
        }
        return true;
      }
      if (event.phase !== 'press') return false;
      if (event.action === 'previousTab' || event.action === 'nextTab') {
        commitPlacing();
        const i = keys.indexOf(placing.key);
        placing.key = keys[(i + (event.action === 'nextTab' ? 1 : -1) + keys.length) % keys.length];
        boxSpot();
        return true;
      }
      if (event.action === 'secondary') { resetSpot(placing.key); return true; }
      if (event.action === 'accept') { leavePlacing(); return true; }
      return false;
    }

    // X: this charge back where its arrangement puts it
    async function resetSpot(key) {
      placing.live = {};
      clearTimeout(placing.settle);
      const arms = copy(state.arms);
      const g = chargeGroup(arms, key);
      if (!g || !Array.isArray(g.placed) || !g.placed.length) return;
      g.placed[Number(key.slice(1))] = { x: 0, y: 0, size: 100 };
      await choose(arms);
    }
    async function unplace() {
      placing.live = {};
      clearTimeout(placing.settle);
      const arms = copy(state.arms);
      for (const g of arms.charges || []) delete g.placed;
      await choose(arms);
    }

    mod.root.addEventListener('click', async (event) => {
      const mode = event.target.closest('[data-dher-mode]');
      if (mode) { await switchMode(mode.getAttribute('data-dher-mode')); return; }
      const who = event.target.closest('[data-dher-who]');
      if (who) { await chooseWho(who.getAttribute('data-dher-who')); return; }
      // DHR-49: the family arms back, for the child shown
      if (event.target.closest('[data-dher="family-back-button"]')) { await resetToFamily(state.actor); return; }
      const diff = event.target.closest('[data-dher-diff]');
      if (diff) { await chooseDifference(diff.getAttribute('data-dher-diff')); return; }
      const act = event.target.closest('[data-dher-act]');
      if (act) {
        const what = act.getAttribute('data-dher-act');
        if (what === 'roll') await roll();
        else if (what === 'undo') await undo();
        else if (what === 'place') enterPlacing();
        else if (what === 'unplace') await unplace();
        else if (what === 'copy') copyText($('code').textContent, say);
        else if (what === 'import') await importCode(act.getAttribute('data-dher-from') || 'paste');
        else if (what === 'impaled') await toggleImpaled();
        else if (what === 'design-save') await saveDesign();
        else if (what === 'design-use') await useDesign(act.getAttribute('data-name'));
        else if (what === 'design-delete') await deleteDesign(act.getAttribute('data-name'));
        else if (what === 'draw-use') await useDrawing();  // DHR-23
        else if (what === 'preview3d') await toggle3d('worn');
        else if (what === 'preview3d-horse') await toggle3d('horse');
        else if (what === 'draw-clear') {
          // DHR-97: a clear can be undone
          if (state.drawing) {
            paintRemember(state.drawing);
            state.drawing.cells.fill(0);
          }
          drawEditor($('grid'));
        }
        else if (what === 'offer-yes') await answerOffer(true);  // DHR-20, augmentations
        else if (what === 'offer-no') await answerOffer(false);
        return;
      }
      if (event.target.closest('[data-dher="keep"]')) {
        const current = LAYERS.find((l) => l.id === state.layer);
        if (!current.lock) return;
        state.locks[current.lock] = !state.locks[current.lock];
        drawLayers();
      }
    });

    async function roll() {
      if (state.busy || !state.arms || state.arms.paint) return;
      const reply = await mod.call('roll', { arms: state.arms, locks: state.locks });
      if (reply && reply.arms) await choose(reply.arms);
    }

    async function undo() {
      if (state.busy) return;
      const previous = state.history.pop();
      if (!previous) { say('Nothing to undo.'); return; }
      state.busy = true;
      try {
        if (show(await mod.call('set', { actor: state.actor, arms: previous }))) { say(''); drawWho(); drawLayers(); await drawGrid(); }
      } finally {
        state.busy = false;
      }
    }

    function copyText(code, say) {
      const done = () => say('Copied.');
      const fallback = () => {
        try {
          const area = document.createElement('textarea');
          area.value = code;
          mod.root.appendChild(area);
          area.select();
          const ok = document.execCommand && document.execCommand('copy');
          area.remove();
          if (ok) done(); else say("Copying doesn't work here; select the code and copy it yourself.");
        } catch (e) {
          say("Copying doesn't work here; select the code and copy it yourself.");
        }
      };
      if (root.navigator && navigator.clipboard && navigator.clipboard.writeText) navigator.clipboard.writeText(code).then(done, fallback);
      else fallback();
    }

    // a DH2 code is heraldic arms, a DH3 code a banner; each replaces its own kind and shows it
    async function importCode(from) {
      const field = $(from);
      const code = field.value.trim();
      if (!code) return;
      const tell = (key) => { if (from === 'paste') say(key); else $('ban-message').textContent = t(key); };
      const reply = await mod.call('import', { code });
      if (reply && !reply.error && reply.kind === 'banner' && reply.banner && banner) {
        const yes = await mod.confirm({ text: t('Replace your banner with this one?'), yes: t('Replace'), no: t('Cancel') });
        if (!yes) return;
        field.value = '';
        if (state.actor !== 'player') { state.actor = 'player'; await load(); }  // a banner is the player's own
        const set = await mod.call('banner-set', { banner: reply.banner });
        if (set && !set.error) { banner.reset(); banner.show(set); await switchMode('banner'); }
        return;
      }
      if (!reply || reply.error || !reply.arms) { tell("That isn't a share code I can read."); return; }
      const yes = await mod.confirm({ text: t('Replace your arms with these?'), yes: t('Replace'), no: t('Cancel') });
      if (!yes) return;
      field.value = '';
      await switchMode('heraldic');
      await choose(reply.arms);
    }

    mod.onEvent((name) => {
      if (name === 'tabShown') { applyWords(); loadParty().then(load); }
      // DHR-71: a hidden tab never keeps the controller. DovahHub closing, or another tab, lets go of the Custom grid,
      // the banner's stage and picker, and placing the charges, as B would; the next open starts on the page's buttons.
      if (name === 'tabHidden') {
        // DHR-91: DovahHub ends the 3D view itself on a tab change; the tab shows the arms again, not its empty frame
        if (state.shown3d) show3d(false);
        leavePaintPad();
        if (placing.pad) leavePlacing();
        if (banner) banner.leave();
      }
    });
    wirePlacing();
    wireBlazon();
    applyWords();
    loadParty().then(load);
  }

  // SAVE-LEAK: the DLL's state reply says which game it is (a number that changes on each load or new game). When it
  // changes, forget what belonged to the game before: the undo history (an undo would put that save's arms back), the
  // locks, the chosen layer and whose arms were shown. True when it was another game.
  function newGame(state, game) {
    if (typeof game !== 'number') return false;
    const changed = state.game !== null && state.game !== game;
    state.game = game;
    if (!changed) return false;
    state.history = [];
    state.locks = {};
    state.layer = 'shape';
    state.paintDraft = null;
    state.drawing = null;  // DHR-91: "Draw a charge" starts from this game's arms, not the last save's drawing
    state.actor = 'player';
    state.difference = 'none';
    return true;
  }

  // DHR-115: the requests that change the save's arms or banners carry the game the page last saw. The DLL refuses one
  // from another game ({error:"game"}): the page was still showing the save before (an undo before load() replied, or a
  // change delivered after a load). Then the page loads again, and newGame forgets that save's undo history.
  const SAVE_CHANGES = ['set', 'banner-set', 'banner-mode', 'banner-from-arms', 'import', 'family-reset', 'difference', 'livery', 'offer'];
  // DHUB-243: DovahHub freezes the module object, so its call can't be set on a child of it (strict mode throws: the
  // page never started, and Magelight 1.11 crashed reporting the error). The child gets a call of its own instead;
  // root and the rest stay the module's.
  function saveGuarded(mod, state, onOtherGame) {
    const call = async (name, payload) => {
      const stamped = SAVE_CHANGES.includes(name) && typeof state.game === 'number' ? Object.assign({}, payload, { game: state.game }) : payload;
      const reply = await mod.call(name, stamped);
      if (reply && reply.error === 'game') onOtherGame();
      return reply;
    };
    return Object.create(mod, { call: { value: call, enumerable: true } });
  }

  // the layer table for the page tests (tests/page/herald.test.cjs); the page itself never reads this
  root.DovahHeraldryPage = { LAYERS, CLOSE_UP, tidy, t, newGame, SAVE_CHANGES, saveGuarded, setLanguage: (code) => { language = code; },
    earnHint, setThaneUnread: (list) => { thaneUnread = list || []; },  // DHR-68: for the page tests
    paintHex, paintCells, strokeCells, paintDraft, paintAction, paintKey,  // DHR-69
    drawDraft, gridTwin, gridSet, gridFlood,  // DHR-97
    WEARS, wearsFigures,  // DHR-98
    LIVERIES, wearingSummary,  // DHR-100
    quarterOptions, setQuarterCoats: (c) => { quarterCoats = c; },  // DHR-99
    takes, setPacks: (list) => { PACKS = list || []; } };  // DHR-89: for the page tests

  // DovahHub runs a module's scripts in name order (herald.js before locales.js), so start a moment later.
  function boot(tries) {
    const mod = typeof root.dovahhubModule === 'function' ? root.dovahhubModule('heraldry') : null;
    if (mod && mod.root && mod.root.querySelector('[data-dher="grid"]')) start(mod);
    else if (tries > 0) setTimeout(() => boot(tries - 1), 100);
  }
  if (typeof document !== 'undefined') setTimeout(() => boot(50), 0);
})(typeof globalThis !== 'undefined' ? globalThis : this);
