// DHUB-221: the party card's own settings page (Settings › People › Party card), its preview, and Move and size.
//
// The page: every row writes one key of DovahHub.ini's [CompanionHUD] section through dovahhubSetPartyCard, and the
// settings native sends back (dovahhubSetSettings' partyCard) put every control right. The side panel draws the card
// with companion-hud.js, the HUD's own renderer: the real party (dovahhubPartyCardState, answered with
// dovahhubPartyCardNow) or a sample one.
//
// Move and size: DovahHub's own view takes the input (Magelight never gives it to a HUD view), its panels go and the game
// shows behind. A live copy of the card sits where it is, over faint outlines of the game's own HUD. Drag it, or move it
// with the keys or the pad; it snaps to the screen's margins and centre lines and to the game's HUD. Enter or A saves,
// Esc or B leaves it as it was. Opened from the card's key (held a second), leaving it closes DovahHub again.
(function () {
  'use strict';

  window.DovahHubPagePartyCard = function (deps) {
    const P = deps.P;
    const Card = window.DovahPartyCard;
    const I18n = window.DovahHubI18n;
    const setText = (element, value) => I18n.setText(element, value);
    function el(tag, cls, text) {
      const e = document.createElement(tag);
      if (cls) e.className = cls;
      if (text != null) setText(e, text);
      return e;
    }
    // DHUB-239: a party face the card can't load by its path (DovahHub's pictures aren't in the page folder) is
    // asked of native, and handed back to the card that wanted it.
    function askFace(cardOf) {
      return function (path) {
        if (!window.DovahHubPictures) return;
        window.DovahHubPictures.load(path, function (url) {
          const card = cardOf();
          if (card) card.imageData(path, url);
        });
      };
    }

    // ---- the settings, as DovahHub.ini has them (key: value as text) ----
    const DEFAULTS = {
      Anchor: 'topLeft', OffsetX: '0.0250', OffsetY: '0.1200', Scale: '100', Layout: 'vertical', Opacity: '90', Show: 'always',
      FadeWhenIdle: 'false', ShowYourself: 'false', Summons: 'true', Mounts: 'true', AwayMembers: 'true', Size: 'auto', MostRows: '8',
      Portraits: 'true', Level: 'true', CombatState: 'true', LowHealthWarning: 'true', LowHealthPercent: '25', Direction: 'true',
      DamageLine: 'true', Key: '0'
    };
    let saved = Object.assign({}, DEFAULTS);
    let on = false;
    let available = false;
    let damageRunning = false;
    const truth = value => value === 'true';
    // an offset as DovahHub.ini keeps it, four places, and never "-0.0000"
    const fraction = value => (Math.abs(value) < 0.00005 ? 0 : value).toFixed(4);
    function lookOf(map) {
      return {
        anchor: map.Anchor, x: Number(map.OffsetX), y: Number(map.OffsetY), scale: Number(map.Scale), horizontal: map.Layout === 'horizontal',
        opacity: Number(map.Opacity), mostRows: Number(map.MostRows), portraits: truth(map.Portraits), level: truth(map.Level),
        combatState: truth(map.CombatState), lowWarning: truth(map.LowHealthWarning), direction: truth(map.Direction),
        damageLine: truth(map.DamageLine), language: ''
      };
    }
    function send(changes) {
      if (typeof window.dovahhubSetPartyCard !== 'function') return false;
      Object.assign(saved, changes);
      window.dovahhubSetPartyCard(JSON.stringify({ changes: changes }));
      afterChange();
      return true;
    }

    // ---- the party drawn in the preview and Move and size ----
    let party = null;       // the real party now, as native built it: { rows, frame } (null: none or not asked yet)
    function sampleParty() {
      const rows = [
        { id: 1, kind: 'member', name: 'Lydia', level: 24, health: 100, magicka: 38, stamina: 91, state: 'active' },
        { id: 2, kind: 'member', name: 'Serana', level: 44, health: 96, magicka: 72, stamina: 100, state: 'active' },
        { id: 3, kind: 'member', name: 'J\'zargo', level: 31, health: 100, magicka: 85, stamina: 64, state: 'active', arrow: 195, metres: 31 }
      ];
      return { rows: rows, frame: { order: [1, 2, 3], count: 3 } };
    }
    function isSample() {
      return !party || !(party.rows.length || (party.frame.more || []).length || (party.frame.away || []).length);
    }
    // The state to draw, with the size the Size setting gives (native's ChooseSize: Auto is Full to 4, Compact to 8).
    function drawState(map) {
      const source = isSample() ? sampleParty() : party;
      const frame = Object.assign({ order: [], more: [], away: [], fight: false, idle: false }, source.frame);
      const count = frame.order.length;  // the rows drawn, as native counts them (DHUB-233): folded members don't count
      frame.size = map.Size !== 'auto' ? map.Size : count <= 4 ? 'full' : count <= 8 ? 'compact' : 'minimal';
      return { reset: true, rows: source.rows, frame: frame };
    }
    let askTimer = 0;
    function askParty() {
      clearTimeout(askTimer);
      askTimer = setTimeout(function () {
        if (typeof window.dovahhubPartyCardState === 'function') window.dovahhubPartyCardState('{}');
      }, 150);
    }
    window.dovahhubPartyCardNow = function (state) {
      party = state && Array.isArray(state.rows) ? { rows: state.rows, frame: state.frame || { order: [] } } : null;
      drawPreview();
      if (edit) edit.redraw(true);
    };

    // ---- the page ----
    const route = document.querySelector('[data-route-panel="settings"]');
    const mainPanel = route.querySelector('.hearth-settings-panel');
    const mainSide = document.getElementById('settings-side-panel');
    const page = document.getElementById('party-card-page');
    const side = document.getElementById('party-card-side');
    const hudRow = document.getElementById('setting-companion-hud-row');
    const hudTick = document.getElementById('setting-companion-hud');

    // The People row's Set up button, beside its switch.
    const setUp = el('button', 'hearth-proof-button pcs-setup', P('Set up'));
    setUp.type = 'button';
    const rowControls = el('div', 'pcs-row-controls');
    hudTick.replaceWith(rowControls);
    rowControls.append(setUp, hudTick);
    setUp.addEventListener('click', function () { openPage(); });

    const controls = {};     // key: { set(value) }
    function row(title, note, control) {
      const r = el('div', 'hearth-setting-row dv-setting-row');
      const label = el('div', 'hearth-setting-label dv-setting-row__label');
      const b = el('b');
      b.appendChild(el('span', '', title));
      label.appendChild(b);
      if (note) { const small = el('small'); small.appendChild(el('span', '', note)); label.appendChild(small); }
      r.append(label, control);
      return r;
    }
    // Controls name their setting in camelCase (showYourself); DovahHub.ini's key starts with a capital (ShowYourself).
    const ini = name => name.charAt(0).toUpperCase() + name.slice(1);
    function tick(title, name, onClick) {
      const key = name && ini(name);
      const button = el('button', 'wf-check wf-check--solo');
      button.type = 'button';
      button.setAttribute('role', 'checkbox');
      I18n.setAttribute(button, 'aria-label', title);
      button.addEventListener('click', onClick || function () { send({ [key]: button.getAttribute('aria-checked') === 'true' ? 'false' : 'true' }); });
      if (key) controls[key] = { set: function (value) { button.setAttribute('aria-checked', value === 'true' ? 'true' : 'false'); } };
      return button;
    }
    function choice(title, name, choices) {
      const key = ini(name);
      const button = window.DovahHubChoices.button({ choices: choices, value: saved[key], label: title, onChoose: function (value) { send({ [key]: String(value) }); } });
      controls[key] = { set: function (value) { button.setChoice(value); } };
      return button;
    }
    function slider(title, name, min, max, step, percent) {
      const key = ini(name);
      const box = el('span', 'pcs-slider');
      const input = el('input', 'dv-slider');
      input.type = 'range';
      input.min = String(min); input.max = String(max); input.step = String(step);
      I18n.setAttribute(input, 'aria-label', title);
      const value = el('b');
      box.append(input, value);
      const show = function () {
        input.style.setProperty('--dv-value', ((Number(input.value) - min) / (max - min) * 100) + '%');
        setText(value, percent ? P('{0}%', [input.value]) : input.value);
      };
      input.addEventListener('input', function () {
        show();
        // the preview follows while it's dragged; the setting is saved when it's let go
        drawPreview(Object.assign({}, saved, { [key]: input.value }));
      });
      input.addEventListener('change', function () { if (input.value !== saved[key]) send({ [key]: input.value }); });
      controls[key] = { set: function (v) { if (document.activeElement !== input || !input.matches(':active')) { input.value = v; show(); } } };
      return box;
    }
    function button(text, onClick) {
      const b = el('button', 'hearth-proof-button pcs-button', text);
      b.type = 'button';
      b.addEventListener('click', onClick);
      return b;
    }
    function kicker(text) { const k = el('div', 'hearth-detail-kicker'); k.appendChild(el('span', '', text)); return k; }

    let loadoutKeys = [];
    function keyChoices() {
      const open = deps.openKey();
      return [{ value: '0', label: P('Not set') }].concat(deps.keys.filter(k => k.code !== open && (!loadoutKeys.includes(k.code) || k.code === Number(saved.Key))).map(k => ({ value: String(k.code), label: k.label })));
    }

    // the toolbar
    const toolbar = el('div', 'hearth-panel-toolbar');
    const heading = el('div');
    const crumb = kicker(P('Settings › People'));
    const h2 = el('h2');
    h2.appendChild(el('span', '', P('Party card')));
    const intro = el('p', 'hearth-panel-description');
    intro.append(el('span', '', P('Your party on screen. Every change shows at once and is saved to')), document.createTextNode(' '));
    const code = el('code'); code.textContent = 'DovahHub.ini [CompanionHUD]';
    intro.append(code, document.createTextNode(' '), el('span', '', P('B goes back to Settings.')));
    heading.append(crumb, h2, intro);
    const back = button(P('Back'), function () { closePage(true); });
    back.classList.add('pcs-back');
    toolbar.append(heading, back);

    const body = el('div', 'hearth-settings-body');
    const onTick = tick(P('Show party card'), null, function () {
      hudTick.click();
      onTick.setAttribute('aria-checked', hudTick.getAttribute('aria-checked'));
    });
    body.append(
      row(P('Show party card'), P('The same switch as on Settings › People. It turns on and off at once.'), onTick),
      el('div', 'hearth-rule'), kicker(P('Placement')),
      row(P('Move and size'), P('Drag it where you want it and size it, over the game. Pad: left stick, LB and RB, X to snap.'),
        button(P('Move and size'), function () { startEdit(false); })),
      row(P('Layout'), P('A column of rows, or tiles in a line.'),
        choice(P('Layout'), 'layout', [{ value: 'vertical', label: P('Vertical') }, { value: 'horizontal', label: P('Horizontal') }])),
      row(P('Scale'), null, slider(P('Scale'), 'scale', 60, 160, 5, true)),
      row(P('Opacity'), P('The panel behind the rows. Bars and names stay solid down to 60%.'), slider(P('Opacity'), 'opacity', 30, 100, 5, true)),
      el('div', 'hearth-rule'), kicker(P('When it shows')),
      row(P('Show'), P('It always hides in menus, on loading screens and while DovahHub is open.'),
        choice(P('Show'), 'show', [{ value: 'always', label: P('Always') }, { value: 'combat', label: P('In combat') },
          { value: 'hurt', label: P('When someone is hurt') }, { value: 'combatOrHurt', label: P('In combat or when hurt') }])),
      row(P('Fade when idle'), P('Out of a fight, with everyone above 90%, it fades after 10 seconds.'), tick(P('Fade when idle'), 'fadeWhenIdle'))
    );
    // The key's list leaves out DovahHub's own key, so it's made again when that changes.
    const keyRow = row(P('Show or hide key'), P('Press to hide or show it; hold for a second to move it.'), el('span'));
    let keyListFor = -1;
    function makeKeyChoice() {
      const conflict = loadoutKeys.includes(Number(saved.Key));
      const signature = [deps.openKey(), conflict ? saved.Key : 0, ...loadoutKeys].join(',');
      if (keyListFor === signature) return;
      keyListFor = signature;
      setText(keyRow.querySelector('small span'), conflict ? P('{0} already uses that key.', [P('Loadouts')]) :
        P('Press to hide or show it; hold for a second to move it.'));
      keyRow.lastChild.replaceWith(choice(P('Show or hide key'), 'key', keyChoices()));
    }
    body.append(keyRow,
      el('div', 'hearth-rule'), kicker(P('Who')),
      row(P('Show yourself'), P('Your own row at the top. The game’s HUD already shows your bars.'), tick(P('Show yourself'), 'showYourself')),
      row(P('Summons'), P('Atronachs and thralls, under whoever raised them.'), tick(P('Summons'), 'summons')),
      row(P('Mounts'), P('A horse’s health on its rider’s row.'), tick(P('Mounts'), 'mounts')),
      row(P('Away members'), P('Members far away or left waiting, folded into one line.'), tick(P('Away members'), 'awayMembers')),
      el('div', 'hearth-rule'), kicker(P('Each member')),
      row(P('Size'), P('Auto: Full up to 4, Compact up to 8, Minimal past that.'),
        choice(P('Size'), 'size', [{ value: 'auto', label: P('Auto') }, { value: 'full', label: P('Full') }, { value: 'compact', label: P('Compact') },
          { value: 'minimal', label: P('Minimal') }])),
      row(P('Most rows'), P('The rest fold into “+N more”. Anyone in danger still takes a row.'), slider(P('Most rows'), 'mostRows', 3, 12, 1, false)),
      row(P('Portraits'), null, tick(P('Portraits'), 'portraits')),
      row(P('Level'), null, tick(P('Level'), 'level')),
      row(P('Combat state'), P('A red edge and crossed swords while they fight.'), tick(P('Combat state'), 'combatState'))
    );
    const low = el('div', 'pcs-row-controls');
    low.append(slider(P('Low-health warning'), 'lowHealthPercent', 10, 50, 5, true), tick(P('Low-health warning'), 'lowHealthWarning'));
    const damageRow = row(P('Damage line'), P('In a fight: damage dealt, kills and damage per second. Needs Damage.'), tick(P('Damage line'), 'damageLine'));
    body.append(
      row(P('Low-health warning'), P('The health bar pulses red below this.'), low),
      row(P('Direction and distance'), P('An arrow and metres for anyone over 15 m away or behind you.'), tick(P('Direction and distance'), 'direction')),
      damageRow
    );
    page.append(toolbar, body);
    I18n.setAttribute(page, 'aria-label', P('Party card'));
    I18n.setAttribute(side, 'aria-label', P('Preview'));

    // the side panel: the preview and where it sits
    const previewNote = el('p', 'hearth-detail-note');
    const previewBox = el('div', 'pcs-preview');
    const previewCard = Card.create(previewBox, { place: false, onImageMissing: askFace(function () { return previewCard; }) });
    const stage = el('div', 'pcs-stage');
    const stageCard = el('i', 'pcs-stage-card');
    stage.appendChild(stageCard);
    const whereNote = el('p', 'hearth-detail-note');
    const reset = button(P('Reset position'), function () {
      const preset = Card.presets[0];
      send({ Anchor: preset.anchor, OffsetX: fraction(preset.x), OffsetY: fraction(preset.y) });
    });
    side.append(kicker(P('Preview')), previewNote, previewBox, el('div', 'hearth-rule'), kicker(P('Where it sits')), stage, whereNote, reset);

    const PLACE_NAMES = {
      topLeft: P('Top left'), top: P('Top'), topRight: P('Top right'), left: P('Left'), centre: P('Centre'), right: P('Right'), bottomLeft: P('Bottom left'),
      bottom: P('Bottom'), bottomRight: P('Bottom right'), underCompass: P('Under the compass'), aboveBars: P('Above the bars'), rightMiddle: P('Right middle'),
      leftMiddle: P('Left middle')
    };
    // The place in words: a preset's name when it's at one, else its anchor's.
    function placeName(look) {
      const preset = Card.presets.find(p => p.anchor === look.anchor && Math.abs(p.x - look.x) < 0.002 && Math.abs(p.y - look.y) < 0.002);
      return PLACE_NAMES[preset ? preset.key : look.anchor] || PLACE_NAMES.topLeft;
    }
    function presetIndex(look) {
      return Card.presets.findIndex(p => p.anchor === look.anchor && Math.abs(p.x - look.x) < 0.002 && Math.abs(p.y - look.y) < 0.002);
    }

    function drawPreview(map) {
      map = map || saved;
      if (page.hidden) return;
      const look = lookOf(map);
      previewCard.settings(look);
      previewCard.patch(drawState(map));
      // fit the box: never larger than it is in the game
      const size = previewCard.size();
      const fit = Math.min(1, (previewBox.clientWidth - 2) / Math.max(1, size.width), 300 / Math.max(1, size.height));
      previewCard.element.style.transform = 'scale(' + fit + ')';
      previewBox.style.height = Math.ceil(size.height * fit + 4) + 'px';
      setText(previewNote, isSample() ? P('How it looks with these settings, with a sample party while you have none.') :
        P('How it looks with these settings and your party now.'));
      // where it sits, on a screen the shape of this one
      const w = window.innerWidth, h = window.innerHeight;
      stage.style.aspectRatio = w + ' / ' + h;
      const at = Card.place(look, size.width, size.height, w, h);
      stageCard.style.left = (at.left / w * 100) + '%';
      stageCard.style.top = (at.top / h * 100) + '%';
      stageCard.style.width = (at.width / w * 100) + '%';
      stageCard.style.height = (at.height / h * 100) + '%';
      setText(whereNote, P('{0}. Move and size changes it; Reset position puts it back at the top left.', [placeName(look)]));
    }

    function apply() {
      Object.keys(controls).forEach(function (key) { controls[key].set(saved[key]); });
      onTick.setAttribute('aria-checked', on ? 'true' : 'false');
      damageRow.classList.toggle('pcs-muted', !damageRunning);
      drawPreview();
    }
    let changeTimer = 0;
    function afterChange() {
      drawPreview();
      clearTimeout(changeTimer);
      changeTimer = setTimeout(askParty, 200);
    }

    function openPage() {
      if (!available) return;
      makeKeyChoice();
      mainPanel.hidden = true;
      mainSide.hidden = true;
      page.hidden = false;
      side.hidden = false;
      body.scrollTop = 0;
      apply();
      askParty();
      deps.highlight(onTick);
    }
    function closePage(refocus) {
      if (page.hidden) return;
      page.hidden = true;
      side.hidden = true;
      mainPanel.hidden = false;
      mainSide.hidden = false;
      if (refocus) deps.highlight(setUp);
    }
    // Leaving Settings leaves the page too: Settings opens on its own page next time.
    new MutationObserver(function () { if (route.hidden) closePage(false); }).observe(route, { attributes: true, attributeFilter: ['hidden'] });
    window.addEventListener('resize', function () { if (!page.hidden) drawPreview(); });

    // ---- Move and size ----
    let edit = null;
    const GHOSTS = [
      { name: P('Compass'), css: 'left:50%;top:3.2vh;width:30rem;height:2.1rem;margin-left:-15rem' },
      { name: P('Health'), css: 'left:50%;bottom:5.8rem;width:17rem;height:1.1rem;margin-left:-8.5rem' },
      { name: P('Magicka'), css: 'left:3.2vw;bottom:5.8rem;width:14rem;height:1.1rem' },
      { name: P('Stamina'), css: 'right:3.2vw;bottom:5.8rem;width:14rem;height:1.1rem' },
      { name: null, css: 'left:50%;top:50%;width:1.3rem;height:1.3rem;margin:-.65rem 0 0 -.65rem;border-radius:50%' },
      { name: P('Sneak'), css: 'left:50%;top:44vh;width:3.4rem;height:1.5rem;margin-left:-1.7rem' }
    ];
    const SNAP = 24;
    const MINI = [[6, 10], [50, 10], [94, 10], [94, 50], [94, 90], [50, 84], [6, 90], [6, 50]];  // the presets, in their order

    function startEdit(fromKey) {
      if (edit || !available) return;
      const layer = el('div', 'pce');
      layer.setAttribute('role', 'dialog');
      I18n.setAttribute(layer, 'aria-label', P('Move and size'));
      layer.appendChild(el('div', 'pce-dim'));
      const ghosts = GHOSTS.map(function (g) {
        const e = el('div', 'pce-ghost', g.name || '');
        e.style.cssText = g.css;
        layer.appendChild(e);
        return e;
      });
      const guides = [el('div', 'pce-guide pce-guide--x'), el('div', 'pce-guide pce-guide--y')];
      guides.forEach(g => { g.hidden = true; layer.appendChild(g); });
      const holder = el('div', 'pce-card');
      layer.appendChild(holder);
      const card = Card.create(holder, { place: true, onImageMissing: askFace(function () { return card; }) });
      const frame = el('div', 'pce-frame');
      ['tl', 'tr', 'bl', 'br'].forEach(c => frame.appendChild(el('span', 'pce-handle pce-handle--' + c)));
      card.element.appendChild(frame);

      // the panel: what it is now and the presets
      const panel = el('div', 'pce-panel dv-panel');
      const rows = el('dl', 'pce-rows');
      const value = {};
      [['place', P('Place')], ['scale', P('Scale')], ['layout', P('Layout')], ['party', P('Party')]].forEach(function (pair) {
        rows.append(el('dt', '', pair[1]), value[pair[0]] = el('dd'));
      });
      const mini = el('div', 'pce-mini');
      const points = MINI.map(function (p) {
        const point = el('span', 'pce-pt');
        point.style.left = p[0] + '%'; point.style.top = p[1] + '%';
        mini.appendChild(point);
        return point;
      });
      const miniCard = el('span', 'pce-mini-card');
      mini.appendChild(miniCard);
      const miniLabel = el('div', 'pce-mini-label');
      panel.append(el('p', 'dv-kicker', P('Party card')), el('h2', 'dv-heading', P('Move and size')), rows, mini, miniLabel);
      layer.appendChild(panel);
      const prompts = el('div', 'pce-prompts');
      const promptRow = el('div', 'dv-prompts');
      prompts.appendChild(promptRow);
      layer.appendChild(prompts);
      document.body.appendChild(layer);
      document.documentElement.classList.add('is-party-edit');

      const map = Object.assign({}, saved);
      let device = deps.gamepad() ? 'pad' : 'keys';
      let snapped = { x: null, y: null };
      let leaving = false;
      const screen = () => ({ width: window.innerWidth, height: window.innerHeight });

      function lookNow() { return lookOf(map); }
      function draw() {
        card.settings(lookNow());
        const s = screen();
        const r = card.rect();
        // the guides where it snapped
        guides[0].hidden = snapped.x == null;
        if (snapped.x != null) { guides[0].style.left = Math.round(snapped.x) + 'px'; guides[0].style.top = Math.round(r.top - 40) + 'px'; guides[0].style.height = Math.round(r.height + 80) + 'px'; }
        guides[1].hidden = snapped.y == null;
        if (snapped.y != null) { guides[1].style.top = Math.round(snapped.y) + 'px'; guides[1].style.left = Math.round(r.left - 40) + 'px'; guides[1].style.width = Math.round(r.width + 80) + 'px'; }
        const look = lookNow();
        setText(value.place, placeName(look));
        setText(value.scale, P('{0}%', [look.scale]));
        setText(value.layout, look.horizontal ? P('Horizontal') : P('Vertical'));
        setText(value.party, isSample() ? P('A sample party') : P('Your party now ({0})', [party.frame.count || (party.frame.order || []).length]));
        const at = presetIndex(look);
        points.forEach((p, i) => p.classList.toggle('is-on', i === at));
        miniCard.style.left = (r.left / s.width * 100) + '%';
        miniCard.style.top = (r.top / s.height * 100) + '%';
        miniCard.style.width = (r.width / s.width * 100) + '%';
        miniCard.style.height = (r.height / s.height * 100) + '%';
        setText(miniLabel, device === 'pad' ? P('Presets · {0} cycles them', [deps.controlLabel('west')]) : P('Presets · Tab cycles them'));
        // the panel sits on the other side from the card
        panel.classList.toggle('is-right', r.left + r.width / 2 < s.width / 2);
        drawPrompts(look);
      }
      function prompt(caps, text, action) {
        const b = el('button', 'dv-prompt');
        b.type = 'button';
        b.tabIndex = -1;
        caps.forEach(c => b.appendChild(el('span', 'dv-keycap', c)));
        b.appendChild(el('span', '', text));
        if (action) b.addEventListener('click', action);
        b.addEventListener('mousedown', e => e.preventDefault());
        return b;
      }
      let promptsFor = '';
      function drawPrompts(look) {
        const key = device + (look.horizontal ? 'h' : 'v') + I18n.getLanguage();
        if (key === promptsFor) return;
        promptsFor = key;
        const L = deps.controlLabel;
        const layoutText = look.horizontal ? P('Vertical') : P('Horizontal');
        promptRow.replaceChildren.apply(promptRow, device === 'pad' ? [
          prompt([L('leftThumb').replace(/\s*[(\uff08].*$/, '')], P('Move')),
          prompt([L('leftShoulder'), L('rightShoulder')], P('Size')),
          prompt([L('west')], P('Snap'), nextPreset),
          prompt([L('north')], layoutText, toggleLayout),
          prompt([L('start')], P('Default'), toDefault),
          prompt([L('south')], P('Save'), save),
          prompt([L('east')], P('Cancel'), cancel)
        ] : [
          prompt(['WASD'], P('Move')),
          prompt(['Q', 'E'], P('Size')),
          prompt(['Tab'], P('Snap'), nextPreset),
          prompt(['L'], layoutText, toggleLayout),
          prompt(['⌫'], P('Default'), toDefault),
          prompt(['Enter'], P('Save'), save),
          prompt(['Esc'], P('Cancel'), cancel)
        ]);
      }

      // Moves the card to a rectangle, snapping its edges and centre within 24 px of a line.
      function moveTo(left, top, snap) {
        const s = screen();
        const size = card.size();
        snapped = { x: null, y: null };
        if (snap) {
          const ghostRects = ghosts.map(g => g.getBoundingClientRect());
          const xs = [s.width * 0.025, s.width * 0.975, s.width / 2].concat(...ghostRects.map(g => [g.left, g.right]));
          const ys = [s.height * 0.025, s.height * 0.975, s.height / 2].concat(...ghostRects.map(g => [g.top, g.bottom]));
          const best = function (lines, start, length) {
            let pick = null;
            lines.forEach(function (line) {
              [[0, line], [length, line - length], [length / 2, line - length / 2]].forEach(function (pair) {
                const d = Math.abs(pair[1] - start);
                if (d <= SNAP && (!pick || d < pick.d)) pick = { d: d, to: pair[1], line: line };
              });
            });
            return pick;
          };
          const bx = best(xs, left, size.width), by = best(ys, top, size.height);
          if (bx) { left = bx.to; snapped.x = bx.line; }
          if (by) { top = by.to; snapped.y = by.line; }
        }
        left = Math.min(Math.max(left, 0), s.width - size.width);
        top = Math.min(Math.max(top, 0), s.height - size.height);
        const at = Card.fromRect({ left: left, top: top, width: size.width, height: size.height }, s.width, s.height);
        map.Anchor = at.anchor;
        map.OffsetX = fraction(at.x);
        map.OffsetY = fraction(at.y);
        draw();
      }
      function step(dx, dy) {
        const r = card.rect();
        moveTo(r.left + dx, r.top + dy, false);
      }
      function resize(delta) {
        const r = card.rect();
        const scale = Math.max(60, Math.min(160, Number(map.Scale) + delta));
        if (scale === Number(map.Scale)) return;
        map.Scale = String(scale);
        draw();
        // keep the corner nearest its anchor where it was
        const look = lookNow();
        const share = Card.anchors.indexOf(look.anchor);
        const n = card.rect();
        const col = share % 3, rowAt = Math.floor(share / 3);
        const left = col === 0 ? r.left : col === 2 ? r.right - n.width : r.left + r.width / 2 - n.width / 2;
        const top = rowAt === 0 ? r.top : rowAt === 2 ? r.bottom - n.height : r.top + r.height / 2 - n.height / 2;
        moveTo(left, top, false);
      }
      function nextPreset(back) {
        const at = presetIndex(lookNow());
        const count = Card.presets.length;
        const preset = Card.presets[(at < 0 ? (back === true ? count - 1 : 0) : at + (back === true ? -1 : 1) + count) % count];
        map.Anchor = preset.anchor;
        map.OffsetX = fraction(preset.x);
        map.OffsetY = fraction(preset.y);
        snapped = { x: null, y: null };
        draw();
      }
      function toggleLayout() {
        map.Layout = map.Layout === 'horizontal' ? 'vertical' : 'horizontal';
        draw();
      }
      function toDefault() {
        const preset = Card.presets[0];
        Object.assign(map, { Anchor: preset.anchor, OffsetX: fraction(preset.x), OffsetY: fraction(preset.y), Scale: DEFAULTS.Scale, Layout: DEFAULTS.Layout });
        snapped = { x: null, y: null };
        draw();
      }
      function save() {
        const changes = {};
        ['anchor', 'offsetX', 'offsetY', 'scale', 'layout'].map(ini).forEach(function (key) { if (map[key] !== saved[key]) changes[key] = map[key]; });
        if (Object.keys(changes).length) send(changes);
        leave();
      }
      function cancel() { leave(); }
      function leave() {
        if (leaving) return;
        leaving = true;
        window.removeEventListener('keydown', onKey, true);
        window.removeEventListener('wheel', onWheel, true);
        window.removeEventListener('mousemove', onMove, true);
        window.removeEventListener('mouseup', onUp, true);
        window.removeEventListener('resize', draw);
        if (pop) pop();
        card.dispose();
        layer.remove();
        document.documentElement.classList.remove('is-party-edit');
        edit = null;
        if (fromKey) {
          closePage(false);
          deps.close('party-card');
        } else {
          drawPreview();
        }
      }

      // the keyboard: everything goes to Move and size while it's open, Escape included
      function onKey(event) {
        device = 'keys';
        const k = event.key;
        const fast = event.shiftKey ? 5 : 1;
        const handled = (function () {
          if (k === 'ArrowLeft' || k === 'a' || k === 'A') return step(-8 * fast, 0), true;
          if (k === 'ArrowRight' || k === 'd' || k === 'D') return step(8 * fast, 0), true;
          if (k === 'ArrowUp' || k === 'w' || k === 'W') return step(0, -8 * fast), true;
          if (k === 'ArrowDown' || k === 's' || k === 'S') return step(0, 8 * fast), true;
          if (k === 'q' || k === 'Q' || k === '-' || k === '_') return resize(-5), true;
          if (k === 'e' || k === 'E' || k === '+' || k === '=') return resize(5), true;
          if (k === 'Tab') return nextPreset(event.shiftKey), true;
          if (k === 'l' || k === 'L') return toggleLayout(), true;
          if (k === 'Backspace') return toDefault(), true;
          if (k === 'Enter') return save(), true;
          if (k === 'Escape') return cancel(), true;
          return false;
        }());
        if (handled || !event.ctrlKey) { event.preventDefault(); event.stopPropagation(); }
        if (handled && !leaving) draw();
      }
      function onWheel(event) {
        event.preventDefault();
        event.stopPropagation();
        device = 'keys';
        resize(event.deltaY < 0 ? 5 : -5);
      }
      // the mouse: drag the card
      let drag = null;
      card.element.addEventListener('mousedown', function (event) {
        if (event.button !== 0) return;
        event.preventDefault();
        device = 'keys';
        const r = card.rect();
        drag = { dx: event.clientX - r.left, dy: event.clientY - r.top };
        layer.classList.add('is-dragging');
      });
      function onMove(event) {
        if (!drag) return;
        moveTo(event.clientX - drag.dx, event.clientY - drag.dy, !event.altKey);
      }
      function onUp() {
        if (!drag) return;
        drag = null;
        layer.classList.remove('is-dragging');
      }
      window.addEventListener('keydown', onKey, true);
      window.addEventListener('wheel', onWheel, { capture: true, passive: false });
      window.addEventListener('mousemove', onMove, true);
      window.addEventListener('mouseup', onUp, true);
      window.addEventListener('resize', draw);
      const pop = window.DovahHubOverlays ? window.DovahHubOverlays.push({ name: 'party-card-edit', escape: 'own', close: cancel, closeOnHubClose: true, closeOnTabSwitch: true }) : null;

      // the pad: every button goes to Move and size while it's open
      function onPad(event) {
        if (device !== 'pad') { device = 'pad'; draw(); }
        const press = event.phase === 'press', again = press || event.phase === 'repeat';
        const stick = event.control === 'leftStick';
        const move = { left: [-1, 0], right: [1, 0], up: [0, -1], down: [0, 1] }[event.action];
        if (move) {
          if (again) step(move[0] * (stick ? (event.phase === 'repeat' ? 24 : 12) : 4), move[1] * (stick ? (event.phase === 'repeat' ? 24 : 12) : 4));
          return true;
        }
        if (!press) return true;
        if (event.action === 'previousTab') resize(-5);
        else if (event.action === 'nextTab') resize(5);
        else if (event.action === 'secondary') nextPreset(false);
        else if (event.action === 'tertiary') toggleLayout();
        else if (event.action === 'accept') save();
        else if (event.action === 'cancel') cancel();
        else if (event.control === 'start') toDefault();
        return true;
      }

      edit = {
        pad: onPad,
        redraw: function (fresh) { if (fresh) card.patch(drawState(map)); draw(); }
      };
      card.patch(drawState(map));
      draw();
      askParty();
    }

    let keyPending = false, keyWait = 0;
    function fromKeyNow() {
      deps.goSettings();
      openPage();
      startEdit(true);
    }

    // ---- what index.html calls ----
    return {
      // dovahhubSetSettings: the settings native sends on every open and after every change
      settings: function (payload) {
        available = payload.companionHudAvailable === true && typeof window.dovahhubSetCompanionHud === 'function';
        on = payload.companionHud === true;
        damageRunning = payload.partyCardDamage === true;
        loadoutKeys = Array.isArray(payload.loadoutKeys) ? payload.loadoutKeys : [];
        if (payload.partyCard && typeof payload.partyCard === 'object') saved = Object.assign({}, DEFAULTS, payload.partyCard);
        setUp.hidden = !available;
        if (!available) { closePage(false); return; }
        if (!page.hidden) { makeKeyChoice(); apply(); }
        if (keyPending) { keyPending = false; clearTimeout(keyWait); fromKeyNow(); }
      },
      // the pad: Move and size takes every button; on the page, B (not while a slider is being changed) goes back
      controller: function (event, editing) {
        if (edit) return edit.pad(event);
        if (page.hidden || route.hidden) return false;
        if (event.phase === 'press' && (event.action === 'cancel' || event.control === 'back') && !editing && !(window.DovahHubChoices && DovahHubChoices.isOpen())) {
          closePage(true);
          return true;
        }
        return false;
      },
      // DovahHub opened by the card's key, held: straight to Move and size, and closed again after. The settings may
      // come just after the opening call, so it waits a moment for them.
      openFromKey: function () {
        clearTimeout(keyWait);
        if (available) { fromKeyNow(); return; }
        keyPending = true;
        keyWait = setTimeout(function () { if (keyPending) { keyPending = false; deps.close('party-card'); } }, 1500);
      },
      editing: function () { return !!edit; }
    };
  };
}());
