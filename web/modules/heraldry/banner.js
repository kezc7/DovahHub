// DovahHeraldry: the banner editor (DHR-27), the Herald tab's second view. A banner is a background and up to 32
// layers (src/core/heraldry/Banner.h). The DLL draws it and keeps it; this page edits a copy, moves the layer being
// dragged live in the drawing (each layer is a group, "dhr-ban-l<i>"), and sends every change to the DLL, which
// checks it, stores it and draws it again. Every word goes through t() and the catalogue.
(function (root) {
  'use strict';

  const MAX_LAYERS = 32;
  const MAX_COLOURS = 8;
  const TINCTURES = [['or', 'Gold'], ['argent', 'Silver'], ['gules', 'Red'], ['azure', 'Blue'], ['vert', 'Green'], ['sable', 'Black'], ['purpure', 'Purple']];
  // the renderer's enamel colours, for the swatches (src/core/heraldry/Render.cpp)
  const SWATCH = { or: '#cf9f35', argent: '#ebe6d8', gules: '#962227', azure: '#204d8c', vert: '#245c38', sable: '#1d1a17', purpure: '#583068' };
  const BACKGROUNDS = [['heater', 'Heater'], ['kite', 'Kite'], ['round', 'Round'], ['imperial', 'Imperial'], ['banner', 'Banner'], ['flag', 'Flag']];
  // the field may be a fur and have a line (DHR-33), and so may a layer: any layer a fur, a stripe or chevron a line
  // (DHR-39). A fur's swatch is a sketch of it, drawn by herald.css (.dher-ban__swatch.is-ermine, .is-vair); in the
  // layer list its dot is the fur's ground.
  const FURS = [['ermine', 'Ermine'], ['vair', 'Vair'], ['potent', 'Potent']];
  const FUR_DOT = { ermine: '#ebe6d8', vair: '#204d8c', potent: '#204d8c' };
  const LAYER_LINES = ['shape:stripe', 'shape:chevron'];
  const LINES = [['straight', 'Straight'], ['wavy', 'Wavy'], ['embattled', 'Embattled'], ['indented', 'Indented'], ['engrailed', 'Engrailed'],
    ['invected', 'Invected'], ['dancetty', 'Dancetty'], ['nebuly', 'Nebuly'], ['raguly', 'Raguly'], ['dovetailed', 'Dovetailed']];
  const TAKES_LINE = ['perPale', 'perFess', 'perBend', 'perBendSinister', 'quarterly', 'perChevron', 'paly', 'barry', 'perSaltire', 'bendy', 'bendySinister'];
  const DIVISIONS = [['plain', 'Plain'], ['perPale', 'Per pale'], ['perFess', 'Per fess'], ['perBend', 'Per bend'], ['perBendSinister', 'Per bend sinister'],
    ['quarterly', 'Quarterly'], ['perChevron', 'Per chevron'], ['gyronny', 'Gyronny'], ['paly', 'Paly'], ['barry', 'Barry'], ['chequy', 'Chequy'],
    ['perSaltire', 'Per saltire'], ['bendy', 'Bendy'], ['bendySinister', 'Bendy sinister']];
  const ARTS = [['dragon', 'Dragon'], ['wolf', "Wolf's head"], ['wolfRampant', 'Rampant wolf'], ['bear', 'Walking bear'], ['bearRampant', 'Rampant bear'],
    ['horse', "Horse's head"], ['horseRampant', 'Rampant horse'], ['hawk', 'Hawk'], ['sabreCat', "Sabre cat's head"], ['sabreCatRampant', 'Rampant sabre cat'],
    ['mammoth', 'Mammoth'], ['mammothRampant', 'Rampant mammoth'], ['tree', 'Tree'], ['sword', 'Sword'], ['axe', 'Axe'], ['crown', 'Crown'], ['moon', 'Moon'],
    ['sun', 'Sun'], ['tower', 'Tower'], ['ship', 'Ship'], ['anvil', 'Anvil'],
    ['shape:stripe', 'Stripe'], ['shape:roundel', 'Roundel'], ['shape:ring', 'Ring'], ['shape:star', 'Star'], ['shape:chevron', 'Chevron'], ['shape:border', 'Border'],
    // DHR-45: the library of plain shapes
    ['shape:lozenge', 'Lozenge'], ['shape:mascle', 'Mascle'], ['shape:triangle', 'Triangle'], ['shape:cross', 'Cross'], ['shape:saltire', 'Saltire'],
    ['shape:crescent', 'Crescent'], ['shape:heart', 'Heart'], ['shape:crossFormee', 'Cross formée'], ['shape:starSix', 'Six-pointed star'], ['shape:hexagon', 'Hexagon']];
  const STRETCHES = ['shape:stripe', 'shape:chevron', 'shape:roundel', 'shape:ring', 'shape:lozenge', 'shape:mascle', 'shape:triangle', 'shape:cross',
    'shape:saltire', 'shape:hexagon'];
  const PRESETS = ['#7a4a22', '#b5651d', '#d9a066', '#8a8f3a', '#3f6b5a', '#2e5e7a', '#5b4a8a', '#8a3a5b', '#c2b280', '#6e6e6e', '#c8c8c8', '#3b2a1e'];

  const copy = (x) => JSON.parse(JSON.stringify(x));
  const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
  const half = (v) => Math.round(v * 2) / 2;
  // DHR-92: the charges a banner gets only from "Start from my arms" (the office charges are earned, so they aren't in
  // the art picker): named in the layer list with the Herald tab's words
  const FROM_ARMS = [['elk', 'Elk'], ['goat', 'Goat'], ['eye', 'Eye with rays'], ['battleAxe', 'Battle-axe'], ['lozenge', 'Lozenge over a ring'],
    ['hand', 'Open hand'], ['cogwheel', 'Cogwheel']];
  const artLabel = (art) => (ARTS.find((a) => a[0] === art) || FROM_ARMS.find((a) => a[0] === art) || [art, art])[1];
  const isShape = (art) => art.indexOf('shape:') === 0;

  // ---- pure helpers (tests/page/banner.test.cjs) ---------------------------------------------------------------------
  // the box a layer covers in the 200 x 240 drawing, before its turn
  function layerBox(l) {
    const w = l.size, h = STRETCHES.includes(l.art) && l.h ? l.h : l.size;
    return { x: l.x - w / 2, y: l.y - h / 2, w, h };
  }

  // snapping: the centre lines within 3 units, turns to 15 degrees
  function snapPlace(x, y, on) {
    if (!on) return [half(x), half(y)];
    return [Math.abs(x - 100) < 3 ? 100 : half(x), Math.abs(y - 120) < 3 ? 120 : half(y)];
  }
  function snapTurn(turn, on) {
    const t = ((Math.round(turn) % 360) + 360) % 360;
    return on ? (Math.round(t / 15) * 15) % 360 : t;
  }

  // the left/right twin of a layer
  function mirrored(l) {
    const m = copy(l);
    m.x = half(200 - l.x);
    m.mirror = !l.mirror;
    m.turn = (360 - (l.turn || 0)) % 360;
    return m;
  }

  // a colour that reads on the background: the first tincture the field doesn't use, metal on colour first
  function contrast(b) {
    const used = b.field.tinctures;
    const order = ['or', 'argent', 'gules', 'azure', 'sable', 'vert', 'purpure'];
    return order.find((x) => !used.includes(x)) || 'or';
  }

  // a fresh layer at the centre, in front
  function newLayer(b, art) {
    const l = { art, x: 100, y: 120, size: isShape(art) ? 40 : 70, turn: 0, mirror: false, outline: true, colour: contrast(b) };
    if (art === 'shape:stripe') { l.size = 30; l.h = 260; }
    if (art === 'shape:border') l.size = 8;
    return l;
  }

  // the colour value as the model has it: a tincture name, or the custom colour's index
  function colourOf(b, value) {
    if (typeof value === 'number') return (b.colours || [])[value] || '#808080';
    return SWATCH[value] || FUR_DOT[value] || '#808080';
  }

  // a custom colour into the banner (or the one already there), returning its index; null when 8 are in use
  function addColour(b, hex) {
    b.colours = b.colours || [];
    const at = b.colours.indexOf(hex);
    if (at >= 0) return at;
    if (b.colours.length >= MAX_COLOURS) return null;
    b.colours.push(hex);
    return b.colours.length - 1;
  }

  // ---- the editor --------------------------------------------------------------------------------------------------
  function create(mod, host) {
    const t = host.t;
    let settle = null;   // a live change waiting to be sent
    let gesture = null;  // a drag, corner, turn or pinch under way
    const $ = (name) => mod.root.querySelector(`[data-dher="${name}"]`);
    const ed = { banner: null, code: '', sel: -1, history: [], busy: false, pending: null, picker: null, pickerFrom: null, pickPad: null, snap: true, guides: true, pad: null, fine: false, repeats: 0, grid: 0 };

    function say(key) { $('ban-message').textContent = key ? t(key) : ''; }
    const layer = () => (ed.banner && ed.sel >= 0 ? ed.banner.layers[ed.sel] : null);

    // ---- showing what the DLL drew --------------------------------------------------------------------------------
    // mine: the page's own newer copy, while a hand is still on a layer; the drawing then follows it, not the reply
    function show(reply, mine) {
      if (!reply || reply.error || !reply.banner) return false;
      ed.banner = reply.banner;
      ed.code = reply.code || '';
      $('ban-art').innerHTML = reply.svg;
      $('ban-code').textContent = ed.code;
      if (ed.sel >= ed.banner.layers.length) ed.sel = ed.banner.layers.length - 1;
      if (mine && mine.layers.length === reply.banner.layers.length && ed.sel >= 0) {
        remember(ed.sel);
        ed.banner = mine;
        liveMove(ed.sel);
      }
      drawAll();
      return true;
    }

    function drawAll() {
      drawList();
      drawSelection();
      drawProps();
      $('ban-count').textContent = `${ed.banner.layers.length} / ${MAX_LAYERS}`;
      mod.root.querySelector('.dher-ban__stage').classList.toggle('is-guides', ed.guides);
    }

    // every change goes to the DLL: it checks the banner, stores it, draws it, and tells the other mods
    async function commit(banner, keepHistory) {
      if (ed.busy) { ed.pending = banner; return; }
      ed.busy = true;
      try {
        const before = ed.banner;
        const reply = await mod.call('banner-set', { banner });
        if (show(reply, settle || gesture ? ed.banner : null)) {
          if (!keepHistory) { ed.history.push(before); if (ed.history.length > 20) ed.history.shift(); }
          say('');
        } else {
          say("That change couldn't be made.");
        }
      } finally {
        ed.busy = false;
        if (ed.pending) { const next = ed.pending; ed.pending = null; commit(next, true); }
      }
    }

    // a change made live (drag, pad, wheel): shown at once in the drawing, sent once the hand stops
    function soon() {
      clearTimeout(settle);
      settle = setTimeout(() => { settle = null; commit(copy(ed.banner)); }, 260);
    }
    function now() {
      if (settle) { clearTimeout(settle); settle = null; commit(copy(ed.banner)); }
    }

    function change(fn) {
      const b = copy(ed.banner);
      fn(b);
      return commit(b);
    }

    // ---- the layer list (front first) ------------------------------------------------------------------------------
    function drawList() {
      const list = $('ban-layers');
      list.innerHTML = '';
      const layers = ed.banner.layers;
      if (!layers.length) {
        const p = document.createElement('p');
        p.className = 'hearth-detail-note';
        p.textContent = t('No layers yet. Add one to start.');
        list.appendChild(p);
      }
      for (let i = layers.length - 1; i >= 0; i--) {
        const l = layers[i];
        const b = document.createElement('button');
        b.type = 'button';
        b.className = 'dv-row dher-ban__item' + (i === ed.sel ? ' is-selected' : '');
        b.setAttribute('aria-pressed', String(i === ed.sel));
        b.setAttribute('data-ban-layer', String(i));
        // DovahHub's pad keeps its highlight on a rebuilt button only by this id
        b.setAttribute('data-meridian-id', 'dher-ban-layer-' + i);
        const dot = document.createElement('span');
        dot.className = 'dher-ban__dot';
        dot.style.background = colourOf(ed.banner, l.colour);
        const name = document.createElement('span');
        name.textContent = t(artLabel(l.art)) + (l.mirror ? ' · ' + t('mirrored') : '');
        b.appendChild(dot);
        b.appendChild(name);
        // DHR-87: a pad's or a key's press puts the controller on the drawing; a mouse click only selects
        b.addEventListener('click', (event) => { ed.sel = i; drawAll(); if (event.detail === 0) enterPad(); });
        list.appendChild(b);
      }
      const full = layers.length >= MAX_LAYERS;
      for (const what of ['add', 'duplicate', 'mirror-copy']) $('ban-' + what).disabled = full || (what !== 'add' && !layer());
      for (const what of ['up', 'down', 'delete']) $('ban-' + what).disabled = !layer();
      $('ban-up').disabled = !layer() || ed.sel >= layers.length - 1;
      $('ban-down').disabled = !layer() || ed.sel <= 0;
      $('ban-full').hidden = !full;
    }

    // ---- the selection box over the drawing --------------------------------------------------------------------------
    function drawSelection() {
      const box = $('ban-sel');
      const l = layer();
      // a border runs round the edge: no box to drag, only its width
      if (!l || l.art === 'shape:border') {
        box.hidden = true;
        $('ban-status').textContent = l ? `${t(artLabel(l.art))} · ${l.size}` : '';
        return;
      }
      const r = layerBox(l);
      box.hidden = false;
      box.style.left = (r.x / 200) * 100 + '%';
      box.style.top = (r.y / 240) * 100 + '%';
      box.style.width = (r.w / 200) * 100 + '%';
      box.style.height = (r.h / 240) * 100 + '%';
      box.style.transform = `rotate(${l.turn || 0}deg)`;
      $('ban-status').textContent = `${t(artLabel(l.art))} · ${l.x}, ${l.y} · ${l.size} · ${l.turn || 0}°`;
    }

    // the layer's group in the drawing, moved live
    function liveMove(i) {
      const l = ed.banner.layers[i];
      const g = mod.root.querySelector(`#dhr-ban-l${i}`);
      if (!g || l.art === 'shape:border') return;
      const k = g.__size ? l.size / g.__size : 1;
      const kh = g.__h ? (l.h || l.size) / g.__h : k;
      g.setAttribute('transform', `translate(${l.x} ${l.y})${l.turn ? ` rotate(${l.turn})` : ''}${k !== 1 || kh !== k ? ` scale(${k} ${kh})` : ''}`);
      drawSelection();
    }
    function remember(i) {
      const g = mod.root.querySelector(`#dhr-ban-l${i}`);
      const l = ed.banner.layers[i];
      if (g && !g.__size) { g.__size = l.size; g.__h = l.h || l.size; }
    }

    // ---- the selected layer's settings -----------------------------------------------------------------------------
    function drawProps() {
      const panel = $('ban-layer');
      const l = layer();
      $('ban-none').hidden = !!l;
      panel.hidden = !l;
      drawBackground();
      if (!l) return;
      $('ban-art-name').textContent = t(artLabel(l.art));
      const lined = LAYER_LINES.includes(l.art);
      $('ban-layer-line-row').hidden = !lined;
      $('ban-layer-line-label').hidden = !lined;
      $('ban-layer-line-name').textContent = t((LINES.find((x) => x[0] === (l.line || 'straight')) || LINES[0])[1]);
      swatches($('ban-colours'), ed.banner, l.colour, (value) => change((b) => { b.layers[ed.sel].colour = value; }), true, true);
      setRange('ban-size', l.size);
      setRange('ban-turn', l.turn || 0);
      const stretch = STRETCHES.includes(l.art);
      $('ban-stretch-row').hidden = !stretch;
      $('ban-stretch-label').hidden = !stretch;
      if (stretch) setRange('ban-stretch', l.h || l.size);
      $('ban-turn-row').hidden = l.art === 'shape:border';
      $('ban-turn-row-label').hidden = l.art === 'shape:border';
      toggle('ban-outline', l.outline !== false);
      toggle('ban-mirror', !!l.mirror);
      $('ban-custom').hidden = true;
    }

    function setRange(name, value) {
      const input = $(name);
      input.value = String(value);
      fill(input);
      $(name + '-value').textContent = String(value);
    }

    // the kit's slider: its gold runs to the value (THEME)
    function fill(input) {
      const min = Number(input.min) || 0, max = Number(input.max) || 100;
      input.style.setProperty('--dv-value', (max > min ? ((Number(input.value) - min) * 100) / (max - min) : 0) + '%');
    }

    function toggle(name, on) {
      const b = $(name);
      b.setAttribute('aria-checked', String(on));
      b.querySelector('span:last-child').textContent = t(on ? 'On' : 'Off');
    }

    // the seven tinctures and the banner's custom colours; for a layer, a + to add a custom colour; for the field, the furs
    function swatches(holder, b, current, pick, custom, furs) {
      holder.innerHTML = '';
      const add = (value, hex, label) => {
        const s = document.createElement('button');
        s.type = 'button';
        s.className = 'dher-ban__swatch';
        if (hex) s.style.background = hex;
        else s.classList.add('is-' + value);
        s.title = label;
        s.setAttribute('aria-label', label);
        s.setAttribute('aria-pressed', String(value === current));
        s.setAttribute('data-meridian-id', 'dher-' + holder.getAttribute('data-dher') + '-' + value);
        s.addEventListener('click', () => pick(value));
        holder.appendChild(s);
      };
      for (const [id, label] of TINCTURES) add(id, SWATCH[id], t(label));
      if (furs) for (const [id, label] of FURS) add(id, null, t(label));
      if (!custom) return;
      (b.colours || []).forEach((hex, i) => add(i, hex, t('Custom colour') + ' ' + hex));
      const plus = document.createElement('button');
      plus.type = 'button';
      plus.classList.add('dher-ban__swatch', 'is-add');
      plus.textContent = '+';
      plus.title = t('Add a custom colour');
      plus.setAttribute('aria-label', t('Add a custom colour'));
      plus.setAttribute('data-meridian-id', 'dher-' + holder.getAttribute('data-dher') + '-add');
      plus.addEventListener('click', openCustom);
      holder.appendChild(plus);
    }

    // a custom colour: a preset or red, green and blue sliders; applied to the layer as it changes
    function openCustom() {
      const l = layer();
      if (!l) return;
      const panel = $('ban-custom');
      panel.hidden = false;
      const start = typeof l.colour === 'number' ? ed.banner.colours[l.colour] : PRESETS[0];
      const presets = $('ban-presets');
      presets.innerHTML = '';
      for (const hex of PRESETS) {
        const s = document.createElement('button');
        s.type = 'button';
        s.className = 'dher-ban__swatch';
        s.style.background = hex;
        s.setAttribute('aria-label', hex);
        s.setAttribute('data-meridian-id', 'dher-ban-preset-' + hex.slice(1));
        s.addEventListener('click', () => { setRgb(hex); applyCustom(hex); });
        presets.appendChild(s);
      }
      setRgb(start);
      const first = presets.querySelector('button');
      if (first) first.focus();
    }
    function setRgb(hex) {
      const n = parseInt(hex.slice(1), 16);
      [['ban-red', n >> 16], ['ban-green', (n >> 8) & 255], ['ban-blue', n & 255]].forEach(([name, v]) => setRange(name, v));
      $('ban-hex').value = hex;
    }
    function rgbHex() {
      const v = (name) => clamp(Number($(name).value) || 0, 0, 255);
      return '#' + [v('ban-red'), v('ban-green'), v('ban-blue')].map((x) => x.toString(16).padStart(2, '0')).join('');
    }
    function applyCustom(hex) {
      if (!/^#[0-9a-f]{6}$/i.test(hex) || !layer()) return;
      const b = copy(ed.banner);
      const l = b.layers[ed.sel];
      // the layer's own custom colour changes in place when no other layer shares it; otherwise a new one
      const shared = typeof l.colour === 'number' && b.layers.some((x, i) => i !== ed.sel && x.colour === l.colour);
      if (typeof l.colour === 'number' && !shared) b.colours[l.colour] = hex.toLowerCase();
      else {
        const at = addColour(b, hex.toLowerCase());
        if (at === null) { say('A banner can have up to 8 custom colours.'); return; }
        l.colour = at;
      }
      commit(b);
    }

    // ---- background and pickers ------------------------------------------------------------------------------------
    function drawBackground() {
      const b = ed.banner;
      $('ban-shape-name').textContent = t((BACKGROUNDS.find((x) => x[0] === b.shape) || ['', 'Banner'])[1]);
      $('ban-field-name').textContent = t((DIVISIONS.find((x) => x[0] === b.field.division) || ['', 'Plain'])[1]);
      swatches($('ban-field1'), b, b.field.tinctures[0], (v) => change((x) => { x.field.tinctures[0] = v; }), false, true);
      const divided = b.field.division !== 'plain';
      $('ban-field2-row').hidden = !divided;
      $('ban-field2-label').hidden = !divided;
      if (divided) swatches($('ban-field2'), b, b.field.tinctures[1], (v) => change((x) => { x.field.tinctures[1] = v; }), false, true);
      const lined = TAKES_LINE.includes(b.field.division);
      $('ban-line-row').hidden = !lined;
      $('ban-line-label').hidden = !lined;
      $('ban-line-name').textContent = t((LINES.find((x) => x[0] === (b.field.line || 'straight')) || LINES[0])[1]);
      toggle('ban-snap', ed.snap);
      toggle('ban-guides', ed.guides);
    }

    // a grid of choices, each drawn by the DLL: the art for a layer (or a new one), the background shape, the field
    // from: where the pad goes back to when the picker closes: 'pad' (the drawing) or the data-ban-act of a button
    async function openPicker(kind, from) {
      ed.picker = kind;
      ed.pickerFrom = from || null;
      const b = ed.banner;
      const l = layer();
      let options;
      if (kind === 'art' || kind === 'add') {
        const colour = l && kind === 'art' ? l.colour : contrast(b);
        options = ARTS.map(([art, label]) => {
          const one = { shape: 'round', field: { division: 'plain', tinctures: [colour === 'sable' ? 'argent' : 'sable'] }, colours: copy(b.colours || []), layers: [] };
          const sample = newLayer(b, art);
          sample.colour = colour;
          sample.size = art === 'shape:border' ? 12 : art === 'shape:stripe' ? 50 : 120;
          if (art === 'shape:stripe') sample.h = 190;
          one.layers.push(sample);
          return [label, one, art];
        });
      } else if (kind === 'shape') {
        options = BACKGROUNDS.map(([id, label]) => [label, Object.assign(copy(b), { shape: id }), id]);
      } else if (kind === 'line') {
        options = LINES.map(([id, label]) => { const x = copy(b); x.field.line = id; return [label, x, id]; });
      } else if (kind === 'layer-line') {
        // DHR-43: the layer alone and large, as the art picker shows it, so its edge reads at thumbnail size
        // a layer's line: the first eight (the share code keeps three bits for it)
        options = LINES.slice(0, 8).map(([id, label]) => {
          const one = { shape: 'round', field: { division: 'plain', tinctures: [l.colour === 'sable' ? 'argent' : 'sable'] }, colours: copy(b.colours || []), layers: [] };
          const sample = Object.assign(copy(l), { x: 100, y: 120, turn: 0, line: id });
          sample.size = l.art === 'shape:border' ? 12 : l.art === 'shape:stripe' ? 50 : 120;
          if (l.art === 'shape:stripe') sample.h = 190;
          one.layers.push(sample);
          return [label, one, id];
        });
      } else {
        options = DIVISIONS.map(([id, label]) => {
          const x = copy(b);
          x.field.division = id;
          if (id !== 'plain' && x.field.tinctures.length < 2) x.field.tinctures.push(x.field.tinctures[0] === 'or' ? 'gules' : 'or');
          if (id === 'plain') x.field.tinctures = x.field.tinctures.slice(0, 1);
          return [label, x, id];
        });
      }
      $('ban-picker').hidden = false;
      $('banner').classList.add('is-picking');
      $('ban-picker-title').textContent = t(kind === 'shape' ? 'Background' : kind === 'field' ? 'Field' : kind === 'line' || kind === 'layer-line' ? 'Line of partition' : kind === 'add' ? 'Add a layer' : 'Art');
      const ticket = ++ed.grid;
      const banners = options.map((o) => o[1]);
      const svgs = [];
      let first = 0;
      do {
        const reply = await mod.call('banner-render', { banners, first });
        if (!reply || reply.error || !Array.isArray(reply.svgs)) break;
        svgs.push(...reply.svgs);
        if (!reply.more || reply.next <= first) break;
        first = reply.next;
      } while (first < banners.length);
      if (ticket !== ed.grid) return;
      const grid = $('ban-grid');
      grid.innerHTML = '';
      options.forEach(([label, , id], i) => {
        const o = document.createElement('button');
        o.type = 'button';
        o.className = 'dher__option';
        const current = kind === 'art' ? l && l.art === id : kind === 'shape' ? b.shape === id : kind === 'field' ? b.field.division === id :
          kind === 'line' ? (b.field.line || 'straight') === id : kind === 'layer-line' ? !!l && (l.line || 'straight') === id : false;
        o.setAttribute('aria-pressed', String(!!current));
        o.setAttribute('data-meridian-id', 'dher-ban-pick-' + kind + '-' + i);
        o.innerHTML = svgs[i] || '';
        const caption = document.createElement('span');
        caption.textContent = t(label);
        o.appendChild(caption);
        o.addEventListener('click', () => pick(kind, id, options[i][1]));
        grid.appendChild(o);
      });
      const focus = grid.querySelector('[aria-pressed="true"]') || grid.querySelector('button');
      // the pad stays in the picker while it is open, and B closes it (not DovahHub)
      const input = root.MeridianInput;
      if (input && typeof input.attachNavigation === 'function' && !ed.pickPad) {
        ed.pickPad = input.attachNavigation({ root: $('ban-picker'), initialFocus: focus, onBack: () => { act('close'); return true; } });
      }
      if (focus) focus.focus();
    }

    function closePicker() {
      ++ed.grid;  // DHR-87: a reply still on its way for this picker is dropped
      ed.picker = null;
      ed.pickerFrom = null;
      if (ed.pickPad) { ed.pickPad(); ed.pickPad = null; }
      $('ban-picker').hidden = true;
      $('banner').classList.remove('is-picking');
      $('ban-grid').innerHTML = '';
    }

    // the picker's buttons are gone once it closes: the pad goes back where it came from, not to DovahHub's tabs
    function backFromPicker(from) {
      if (from === 'pad') { enterPad(); return; }
      const button = from && mod.root.querySelector(`[data-ban-act="${from}"]`);
      if (button) button.focus();
    }

    async function pick(kind, id, made) {
      const from = ed.pickerFrom;
      closePicker();
      if (kind === 'add') {
        if (ed.banner.layers.length >= MAX_LAYERS) { say('32 layers is the most a banner can have.'); return; }
        const b = copy(ed.banner);
        b.layers.push(newLayer(b, id));
        ed.sel = b.layers.length - 1;
        await commit(b);
        enterPad();
      } else if (kind === 'art') {
        await change((b) => {
          const l = b.layers[ed.sel];
          l.art = id;
          if (!STRETCHES.includes(id)) delete l.h;
          if (!LAYER_LINES.includes(id)) delete l.line;
        });
        backFromPicker(from);
      } else if (kind === 'layer-line') {
        // the thumbnail is the layer alone (DHR-43): set the line on the banner's own layer
        await change((b) => { b.layers[ed.sel].line = id; });
        backFromPicker(from);
      } else {
        await commit(made);
        backFromPicker(from);
      }
    }

    // ---- actions -----------------------------------------------------------------------------------------------------
    async function act(what) {
      const b = copy(ed.banner);
      const l = layer();
      if (what === 'add') { openPicker('add', 'add'); return; }
      if (what === 'undo') { await undo(); return; }
      if (what === 'roll') { await roll(); return; }
      if (what === 'from-arms') { await fromArms(); return; }
      if (what === 'art') { openPicker('art', 'art'); return; }
      if (what === 'shape' || what === 'field' || what === 'line') { openPicker(what, what); return; }
      if (what === 'layer-line') { if (layer()) openPicker('layer-line', 'layer-line'); return; }
      if (what === 'close') { const from = ed.pickerFrom; closePicker(); backFromPicker(from); return; }
      if (what === 'snap') { ed.snap = !ed.snap; drawBackground(); return; }
      if (what === 'guides') { ed.guides = !ed.guides; drawAll(); return; }
      if (what === 'custom-apply') { applyCustom(rgbHex()); return; }
      if (what === 'hex-apply') { applyCustom($('ban-hex').value.trim()); return; }
      if (what === 'copy') { host.copyText(ed.code, say); return; }
      if (!l) return;
      if ((what === 'duplicate' || what === 'mirror-copy') && b.layers.length >= MAX_LAYERS) { say('32 layers is the most a banner can have.'); return; }
      if (what === 'duplicate') { const d = copy(l); d.x = half(clamp(l.x + 8, 0, 200)); d.y = half(clamp(l.y + 8, 0, 240)); b.layers.splice(ed.sel + 1, 0, d); ed.sel++; }
      else if (what === 'mirror-copy') { b.layers.splice(ed.sel + 1, 0, mirrored(l)); ed.sel++; }
      else if (what === 'up' && ed.sel < b.layers.length - 1) { [b.layers[ed.sel], b.layers[ed.sel + 1]] = [b.layers[ed.sel + 1], b.layers[ed.sel]]; ed.sel++; }
      else if (what === 'down' && ed.sel > 0) { [b.layers[ed.sel], b.layers[ed.sel - 1]] = [b.layers[ed.sel - 1], b.layers[ed.sel]]; ed.sel--; }
      else if (what === 'delete') { b.layers.splice(ed.sel, 1); ed.sel = Math.min(ed.sel, b.layers.length - 1); }
      else if (what === 'outline') b.layers[ed.sel].outline = l.outline === false;
      else if (what === 'mirror') b.layers[ed.sel].mirror = !l.mirror;
      else return;
      await commit(b);
    }

    async function undo() {
      now();
      const previous = ed.history.pop();
      if (!previous) { say('Nothing to undo.'); return; }
      await commit(previous, true);
    }

    async function roll() {
      now();
      const reply = await mod.call('banner-roll', { banner: ed.banner });
      if (reply && reply.banner) await commit(reply.banner);
    }

    async function fromArms() {
      const yes = await mod.confirm({ text: t('Replace your banner with a copy of your arms?'), yes: t('Replace'), no: t('Cancel') });
      if (!yes) return;
      const before = ed.banner;
      if (show(await mod.call('banner-from-arms', {}))) { ed.history.push(before); ed.sel = -1; drawAll(); }
    }

    // a slider moved: size, turn, stretch, or a custom colour's red, green or blue
    function slid(name, value) {
      const l = layer();
      $(name + '-value').textContent = String(value);
      if (name === 'ban-red' || name === 'ban-green' || name === 'ban-blue') { $('ban-hex').value = rgbHex(); return; }
      if (!l) return;
      if (name === 'ban-size') l.size = clamp(Math.round(value), 2, 256);
      else if (name === 'ban-turn') l.turn = clamp(Math.round(value), 0, 359);
      else if (name === 'ban-stretch') l.h = clamp(Math.round(value / 2) * 2, 2, 510);
      remember(ed.sel);
      liveMove(ed.sel);
      soon();
    }

    // ---- mouse and touch on the drawing ------------------------------------------------------------------------------
    const pointers = new Map();

    function toDrawing(event) {
      const r = $('ban-art').getBoundingClientRect();
      return { x: ((event.clientX - r.left) / r.width) * 200, y: ((event.clientY - r.top) / r.height) * 240, scale: 200 / r.width };
    }

    // the frontmost layer under the pointer (the finish's light and grain lie over everything, so look through them)
    function layerAt(event) {
      const all = document.elementsFromPoint ? document.elementsFromPoint(event.clientX, event.clientY) : [document.elementFromPoint(event.clientX, event.clientY)];
      for (const hit of all) {
        const g = hit && hit.closest ? hit.closest('g[id^="dhr-ban-l"]') : null;
        if (g) return Number(g.id.slice('dhr-ban-l'.length));
      }
      return -1;
    }

    function startGesture(event) {
      const l = layer();
      const p = toDrawing(event);
      const handle = event.target.getAttribute && event.target.getAttribute('data-handle');
      if (pointers.size === 2 && l) {
        const [a, b] = [...pointers.values()];
        gesture = { kind: 'pinch', l0: copy(l), d0: Math.hypot(b.x - a.x, b.y - a.y), a0: Math.atan2(b.y - a.y, b.x - a.x), m0: { x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 } };
        return;
      }
      if (handle && l) { gesture = { kind: handle, l0: copy(l), p0: p }; return; }
      const i = layerAt(event);
      if (i < 0) { ed.sel = -1; drawAll(); gesture = null; return; }
      if (i !== ed.sel) { ed.sel = i; drawAll(); }
      gesture = { kind: 'move', l0: copy(ed.banner.layers[i]), p0: p };
    }

    function moveGesture() {
      const l = layer();
      if (!gesture || !l) return;
      remember(ed.sel);
      const pts = [...pointers.values()];
      const p = pts[0];
      if (gesture.kind === 'pinch' && pts.length >= 2) {
        const [a, b] = pts;
        const d = Math.hypot(b.x - a.x, b.y - a.y), ang = Math.atan2(b.y - a.y, b.x - a.x);
        l.size = clamp(Math.round(gesture.l0.size * (d / (gesture.d0 || 1))), 2, 256);
        l.turn = snapTurn((gesture.l0.turn || 0) + ((ang - gesture.a0) * 180) / Math.PI, ed.snap);
        const m = { x: (a.x + b.x) / 2, y: (a.y + b.y) / 2 };
        [l.x, l.y] = snapPlace(clamp(gesture.l0.x + m.x - gesture.m0.x, 0, 200), clamp(gesture.l0.y + m.y - gesture.m0.y, 0, 240), ed.snap);
      } else if (gesture.kind === 'move') {
        [l.x, l.y] = snapPlace(clamp(gesture.l0.x + p.x - gesture.p0.x, 0, 200), clamp(gesture.l0.y + p.y - gesture.p0.y, 0, 240), ed.snap);
      } else if (gesture.kind === 'size') {
        // the corner: the pointer's distance from the centre, in the layer's own turned frame
        const a = (-(l.turn || 0) * Math.PI) / 180;
        const dx = p.x - l.x, dy = p.y - l.y;
        const lx = Math.abs(dx * Math.cos(a) - dy * Math.sin(a)), ly = Math.abs(dx * Math.sin(a) + dy * Math.cos(a));
        if (STRETCHES.includes(l.art)) { l.size = clamp(Math.round(lx * 2), 2, 256); l.h = clamp(Math.round(ly), 1, 255) * 2; }
        else l.size = clamp(Math.round(Math.max(lx, ly) * 2), 2, 256);
      } else if (gesture.kind === 'turn') {
        l.turn = snapTurn((Math.atan2(p.x - l.x, -(p.y - l.y)) * 180) / Math.PI, ed.snap);
      }
      liveMove(ed.sel);
    }

    function wire() {
      const stage = $('ban-art').parentElement;
      stage.addEventListener('pointerdown', (event) => {
        if (event.button === 2) return;
        pointers.set(event.pointerId, toDrawing(event));
        if (stage.setPointerCapture) try { stage.setPointerCapture(event.pointerId); } catch (e) { /* no capture here */ }
        startGesture(event);
        event.preventDefault();
      });
      stage.addEventListener('pointermove', (event) => {
        if (!pointers.has(event.pointerId)) return;
        pointers.set(event.pointerId, toDrawing(event));
        moveGesture();
      });
      const end = (event) => {
        if (!pointers.delete(event.pointerId)) return;
        if (pointers.size === 1 && gesture && layer()) {
          // one finger of a pinch lifted: the other carries on moving the layer
          gesture = { kind: 'move', l0: copy(layer()), p0: [...pointers.values()][0] };
          return;
        }
        if (gesture && layer()) commit(copy(ed.banner));
        gesture = null;
      };
      stage.addEventListener('pointerup', end);
      stage.addEventListener('pointercancel', end);
      stage.addEventListener('wheel', (event) => {
        const l = layer();
        if (!l) return;
        event.preventDefault();
        remember(ed.sel);
        const step = event.deltaY < 0 ? 1 : -1;
        if (event.shiftKey) l.turn = snapTurn((l.turn || 0) + step * 5, false);
        else l.size = clamp(l.size + step * 4, 2, 256);
        liveMove(ed.sel);
        soon();
      }, { passive: false });
      stage.addEventListener('contextmenu', (event) => {
        event.preventDefault();
        const i = layerAt(event);
        if (i >= 0) { ed.sel = i; drawAll(); const art = $('ban-art-button'); if (art) art.focus(); }
      });
      // a keyboard on the drawing: arrows move, [ and ] turn, + and - size
      stage.addEventListener('keydown', (event) => {
        const l = layer();
        if (!l) return;
        const step = event.shiftKey ? 0.5 : 2;
        const keys = { ArrowLeft: [-step, 0], ArrowRight: [step, 0], ArrowUp: [0, -step], ArrowDown: [0, step] };
        remember(ed.sel);
        if (keys[event.key]) { nudge(keys[event.key][0], keys[event.key][1]); event.preventDefault(); return; }
        if (event.key === '[' || event.key === ']') l.turn = snapTurn((l.turn || 0) + (event.key === ']' ? 15 : -15), false);
        else if (event.key === '+' || event.key === '=' || event.key === '-') l.size = clamp(l.size + (event.key === '-' ? -4 : 4), 2, 256);
        else return;
        event.preventDefault();
        liveMove(ed.sel);
        soon();
      });
    }

    function nudge(dx, dy) {
      const l = layer();
      if (!l) return;
      remember(ed.sel);
      [l.x, l.y] = [half(clamp(l.x + dx, 0, 200)), half(clamp(l.y + dy, 0, 240))];
      liveMove(ed.sel);
      soon();
    }

    // ---- the controller on the drawing (DovahHub's MeridianInput) ----------------------------------------------------
    // A on a layer in the list (or on the drawing) takes the pad to the drawing; B gives it back to the page.
    function enterPad() {
      const input = root.MeridianInput;
      const stage = mod.root.querySelector('.dher-ban__stage');
      stage.classList.toggle('is-active', true);
      if (!input || typeof input.attachNavigation !== 'function' || ed.pad || !layer()) return;
      ed.pad = input.attachNavigation({ root: stage, initialFocus: stage, onBack: () => { leavePad(); return true; }, onAction: padAction });
    }

    function leavePad() {
      now();
      if (ed.pad) { ed.pad(); ed.pad = null; }
      mod.root.querySelector('.dher-ban__stage').classList.remove('is-active');
      const item = mod.root.querySelector(`[data-ban-layer="${ed.sel}"]`);
      if (item) item.focus();
    }

    function padAction(event) {
      const l = layer();
      if (event.control === 'leftTrigger') { ed.fine = event.phase !== 'release'; return true; }
      if (!l) return false;
      const dirs = { left: [-1, 0], right: [1, 0], up: [0, -1], down: [0, 1] };
      if (dirs[event.action] && (event.phase === 'press' || event.phase === 'repeat')) {
        ed.repeats = event.phase === 'press' ? 0 : ed.repeats + 1;
        const step = ed.fine ? 0.5 : Math.min(8, 1 + ed.repeats * 0.5);
        nudge(dirs[event.action][0] * step, dirs[event.action][1] * step);
        return true;
      }
      if (event.control === 'rightStick' && event.phase === 'change') {
        remember(ed.sel);
        const dt = event.dt || 0.016;
        if (Math.abs(event.x) > Math.abs(event.y)) l.turn = snapTurn((l.turn || 0) + event.x * 120 * dt * (ed.fine ? 0.25 : 1), false);
        else l.size = clamp(Math.round(l.size * (1 + event.y * dt * (ed.fine ? 0.4 : 1.4))), 2, 256);
        liveMove(ed.sel);
        soon();
        return true;
      }
      if (event.phase !== 'press') return false;
      if (event.action === 'previousTab' || event.action === 'nextTab') {
        const n = ed.banner.layers.length;
        if (n) { now(); ed.sel = (ed.sel + (event.action === 'nextTab' ? 1 : -1) + n) % n; drawAll(); }
        return true;
      }
      if (event.action === 'accept') { leavePad(); openPicker('art', 'pad'); return true; }
      if (event.action === 'secondary') { act('duplicate'); return true; }
      if (event.action === 'tertiary') { leavePad(); openPicker('add', 'pad'); return true; }
      return false;
    }

    // ---- wiring ------------------------------------------------------------------------------------------------------
    mod.root.addEventListener('click', (event) => {
      const button = event.target.closest('[data-ban-act]');
      if (button && !button.disabled) act(button.getAttribute('data-ban-act'));
    });
    mod.root.addEventListener('input', (event) => {
      const name = event.target.getAttribute && event.target.getAttribute('data-dher');
      if (event.target.classList && event.target.classList.contains('dv-slider')) fill(event.target);
      if (name && /^ban-(size|turn|stretch|red|green|blue)$/.test(name)) slid(name, Number(event.target.value));
    });
    mod.root.addEventListener('change', (event) => {
      const name = event.target.getAttribute && event.target.getAttribute('data-dher');
      if (name === 'ban-red' || name === 'ban-green' || name === 'ban-blue') applyCustom(rgbHex());
      else if (name && /^ban-(size|turn|stretch)$/.test(name)) now();
    });
    $('ban-art').parentElement.addEventListener('click', (event) => { if (event.detail === 0) enterPad(); });  // A on the drawing
    wire();

    return {
      show,
      get banner() { return ed.banner; },
      reset() { ed.sel = -1; ed.history = []; closePicker(); },
      leave() { if (ed.pad) leavePad(); closePicker(); },
    };
  }

  root.DovahHeraldryBanner = { create, layerBox, snapPlace, snapTurn, mirrored, newLayer, addColour, contrast, colourOf, ARTS, FROM_ARMS, artLabel, BACKGROUNDS, LINES, FURS, TAKES_LINE, LAYER_LINES, MAX_LAYERS, MAX_COLOURS };
})(typeof globalThis !== 'undefined' ? globalThis : this);
