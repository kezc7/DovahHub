// DHUB-221: the party card (DHUB-201's Companion HUD, upgraded). One renderer draws it wherever it shows: on the HUD view
// (companion-hud.html, fed by hub/CompanionHud.inc), and in DovahHub's own page, as the settings page's preview and in
// Move and size (party-card-edit.js). It's told the look (dovahhubHudSettings' object) and patched with rows and a frame
// (dovahhubHudPatch's): who is shown in which order, who is folded into "+N more", who is away, the size and the fight.
//
//   const card = DovahPartyCard.create(host, { place: true, onDrawn, onImageMissing });
//   card.settings(look); card.patch({ reset, rows, removed, frame });
//
// With place on (the HUD and Move and size), the card sits at its anchor and offset and keeps within the hard limit:
// never more than 45% of the screen's height or 60% of its width. Past that it steps down a size, then folds harder.
(function () {
  'use strict';

  const ICON = {
    sword: '<svg viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-linecap="round" aria-hidden="true">' +
      '<path d="M3 3l9.6 9.6M17 3l-9.6 9.6" stroke-width="1.7"/><path d="M10.2 15.4l5.2-5.2M9.8 15.4L4.6 10.2" stroke-width="1.7"/>' +
      '<path d="M13.4 13.4l2.6 2.6M6.6 13.4L4 16" stroke-width="2.1"/><circle cx="16.9" cy="16.9" r="1.2" fill="currentColor" stroke="none"/>' +
      '<circle cx="3.1" cy="16.9" r="1.2" fill="currentColor" stroke="none"/></svg>',
    horse: '<svg viewBox="0 0 20 20" aria-hidden="true"><path d="M6 18.5V12c0-3.6 1.4-6.6 4.2-8.4L10 1.5l1.9 1.6c2.9.8 4.8 3.1 5.6 6.2l.4 1.8-1.7 1.3-2.1-1.6-1.6.9 1 6.8z" fill="currentColor"/></svg>',
    summon: '<svg viewBox="0 0 16 16" fill="none" stroke="currentColor" stroke-width="1.4" aria-hidden="true"><path d="M8 1.5 14.5 8 8 14.5 1.5 8Z"/><path d="M8 5.5 10.5 8 8 10.5 5.5 8Z" fill="currentColor"/></svg>',
    arrow: '<svg viewBox="0 0 16 16" aria-hidden="true"><path d="M8 .8 14 14.6 8 11 2 14.6Z" fill="currentColor"/></svg>'
  };

  // The interface's words, through DovahHub's catalogue (i18n.js); English without it.
  function format(text, values) {
    return String(text).replace(/\{(\d+)\}/g, function (m, i) { return values && values[i] != null ? values[i] : m; });
  }
  function P(english, values) {
    return window.DovahHubI18n ? window.DovahHubI18n.phrase(english, values) : format(english, values);
  }
  function setText(element, value) {
    if (window.DovahHubI18n) window.DovahHubI18n.setText(element, value);
    else element.textContent = value == null ? '' : String(value);
  }
  function el(tag, cls, html) {
    const e = document.createElement(tag);
    if (cls) e.className = cls;
    if (html) e.innerHTML = html;
    return e;
  }
  const SIZES = ['full', 'compact', 'minimal'];
  const DEFAULT_LOOK = { anchor: 'topLeft', x: 0.025, y: 0.12, scale: 100, horizontal: false, opacity: 90, mostRows: 8, portraits: true,
    level: true, combatState: true, lowWarning: true, direction: true, damageLine: true, language: '' };
  const EMPTY_FRAME = { order: [], more: [], away: [], size: 'full', count: 0, fight: false, idle: false };
  const ANCHORS = ['topLeft', 'top', 'topRight', 'left', 'centre', 'right', 'bottomLeft', 'bottom', 'bottomRight'];

  // The model's Place and FromRect (src/CompanionHudModel.h), for the page: an anchor and an offset inwards from it as a
  // fraction of the screen, kept wholly on screen.
  function share(anchor) {
    const i = Math.max(0, ANCHORS.indexOf(anchor));
    return [(i % 3) * 0.5, Math.floor(i / 3) * 0.5];
  }
  function place(look, width, height, screenWidth, screenHeight) {
    const s = share(look.anchor);
    const dirX = s[0] === 1 ? -1 : 1, dirY = s[1] === 1 ? -1 : 1;
    const w = Math.min(width, screenWidth), h = Math.min(height, screenHeight);
    let left = s[0] * screenWidth - s[0] * w + dirX * look.x * screenWidth;
    let top = s[1] * screenHeight - s[1] * h + dirY * look.y * screenHeight;
    left = Math.min(Math.max(left, 0), screenWidth - w);
    top = Math.min(Math.max(top, 0), screenHeight - h);
    return { left: left, top: top, width: w, height: h };
  }
  function fromRect(rect, screenWidth, screenHeight) {
    const cx = (rect.left + rect.width / 2) / screenWidth, cy = (rect.top + rect.height / 2) / screenHeight;
    const col = cx < 1 / 3 ? 0 : cx < 2 / 3 ? 1 : 2, row = cy < 1 / 3 ? 0 : cy < 2 / 3 ? 1 : 2;
    const anchor = ANCHORS[row * 3 + col];
    const s = share(anchor);
    const dirX = s[0] === 1 ? -1 : 1, dirY = s[1] === 1 ? -1 : 1;
    const clamp = v => Math.max(-1, Math.min(1, v));
    return {
      anchor: anchor,
      x: clamp((rect.left - (s[0] * screenWidth - s[0] * rect.width)) * dirX / screenWidth),
      y: clamp((rect.top - (s[1] * screenHeight - s[1] * rect.height)) * dirY / screenHeight)
    };
  }
  // The eight presets, in the order X (Tab) cycles them: the model's Presets().
  const PRESETS = [
    { key: 'topLeft', anchor: 'topLeft', x: 0.025, y: 0.12 },
    { key: 'underCompass', anchor: 'top', x: 0, y: 0.085 },
    { key: 'topRight', anchor: 'topRight', x: 0.025, y: 0.12 },
    { key: 'rightMiddle', anchor: 'right', x: 0.025, y: 0 },
    { key: 'bottomRight', anchor: 'bottomRight', x: 0.025, y: 0.12 },
    { key: 'aboveBars', anchor: 'bottom', x: 0, y: 0.105 },
    { key: 'bottomLeft', anchor: 'bottomLeft', x: 0.025, y: 0.12 },
    { key: 'leftMiddle', anchor: 'left', x: 0.025, y: 0 }
  ];
  const band = h => h > 60 ? 2 : h > 30 ? 1 : 0;

  function create(host, options) {
    options = options || {};
    const card = el('div', 'pc pc--v');
    card.setAttribute('aria-hidden', 'true');
    card.innerHTML = '<div class="pc-panel"><div class="pc-body">' +
      '<div class="pc-head"><span class="pc-title"></span><span class="pc-count"></span><span class="pc-fight" hidden>' + ICON.sword + '<span></span></span></div>' +
      '<div class="pc-rule"></div><div class="pc-list"></div><div class="pc-subs-alone"></div>' +
      '<div class="pc-more" hidden><span class="pc-label"></span><span class="pc-pips"></span><span class="pc-names"></span></div>' +
      '<div class="pc-away" hidden><span class="pc-label"></span><span class="pc-names"></span></div>' +
      '</div></div>';
    host.appendChild(card);
    const q = s => card.querySelector(s);
    const parts = {
      title: q('.pc-title'), count: q('.pc-count'), fight: q('.pc-fight'), fightText: q('.pc-fight span'), list: q('.pc-list'), alone: q('.pc-subs-alone'),
      more: q('.pc-more'), moreLabel: q('.pc-more .pc-label'), pips: q('.pc-more .pc-pips'), moreNames: q('.pc-more .pc-names'),
      away: q('.pc-away'), awayLabel: q('.pc-away .pc-label'), awayNames: q('.pc-away .pc-names')
    };
    let look = Object.assign({}, DEFAULT_LOOK);
    let frame = Object.assign({}, EMPTY_FRAME);
    const rows = new Map();      // id: the row native sent
    const members = new Map();   // id: its element and parts
    const subs = new Map();      // id: a summon's or a horse's line
    let drawn = '';

    function memberParts(id) {
      let m = members.get(id);
      if (m) return m;
      const e = el('div', 'pc-m', '<div class="pc-face"><span></span><img alt="" hidden></div><div>' +
        '<div class="pc-line"><span class="pc-name"></span><span class="pc-lv"></span><span class="pc-marks">' +
        '<span class="pc-dir" hidden><span>' + ICON.arrow + '</span><em></em></span><span class="pc-chip" hidden></span>' +
        '<span class="pc-sword" hidden>' + ICON.sword + '</span></span></div>' +
        '<div class="pc-bars"><div class="pc-bar h"><b></b><i></i></div><div class="pc-bar mg"><i></i></div><div class="pc-bar st"><i></i></div></div>' +
        '<div class="pc-subs"></div><div class="pc-dmg" hidden></div></div>');
      const f = s => e.querySelector(s);
      m = { element: e, face: f('.pc-face'), initial: f('.pc-face span'), image: f('.pc-face img'), name: f('.pc-name'), level: f('.pc-lv'),
        dir: f('.pc-dir'), arrow: f('.pc-dir > span'), metres: f('.pc-dir em'), chip: f('.pc-chip'), sword: f('.pc-sword'),
        health: f('.pc-bar.h'), loss: f('.pc-bar.h b'), fill: f('.pc-bar.h i'), magicka: f('.pc-bar.mg i'), stamina: f('.pc-bar.st i'),
        subs: f('.pc-subs'), damage: f('.pc-dmg'), last: null, picture: '', waiting: false };
      m.image.addEventListener('load', function () { m.image.hidden = false; });
      m.image.addEventListener('error', function () {
        m.image.hidden = true;
        // Ultralight can fail to read a portrait it wasn't given at load: ask native for it as data, once.
        if (!m.waiting && m.picture && options.onImageMissing) {
          m.waiting = true;
          options.onImageMissing(m.picture);
        }
      });
      members.set(id, m);
      return m;
    }

    function setBar(fill, value) { fill.style.width = Math.max(0, Math.min(100, value)) + '%'; }

    // Health, with the recent loss: a drop leaves the lost part pale for a moment, then it drains (the CSS transition's
    // delay); a heal brightens the bar for a moment.
    function setHealth(m, value) {
      const before = m.last ? m.last.health : null;
      setBar(m.fill, value);
      if (before != null && value > before) {
        m.loss.style.transition = 'none';
        setBar(m.loss, value);
        void m.loss.offsetWidth;
        m.loss.style.transition = '';
        m.health.classList.add('is-heal');
        clearTimeout(m.healTimer);
        m.healTimer = setTimeout(function () { m.health.classList.remove('is-heal'); }, 600);
      } else {
        setBar(m.loss, value);
      }
    }

    function picture(m, row) {
      const path = row.face || '';
      const wanted = path ? path + '?v=' + (row.faceVersion || 0) : '';
      if (m.picture === path && m.version === wanted) return;
      m.picture = path;
      m.version = wanted;
      m.waiting = false;
      m.image.hidden = true;
      if (path) m.image.src = wanted; else m.image.removeAttribute('src');
    }

    function chipFor(row) {
      if (row.state === 'down') return [P('Downed'), true];
      if (row.state === 'fallen') return [P('Fallen'), false];
      if (row.activity === 'waiting') return [P('Waiting'), false];
      if (row.activity === 'relaxing') return [P('Relaxing'), false];
      if (row.activity === 'home') return [P('Home'), false];
      return null;
    }

    function updateMember(m, row) {
      const e = m.element;
      e.classList.toggle('is-self', row.kind === 'player');
      e.classList.toggle('is-combat', !!(look.combatState && row.combat && (row.state === 'active' || row.state === 'down')));
      e.classList.toggle('is-low', !!(look.lowWarning && row.low));
      e.classList.toggle('is-down', row.state === 'down');
      e.classList.toggle('is-fallen', row.state === 'fallen');
      if (m.name.textContent !== row.name) m.name.textContent = row.name;
      m.initial.textContent = Array.from(String(row.name || '').trim())[0] || '';
      picture(m, row);
      m.level.hidden = !look.level || !(row.level > 0);
      if (!m.level.hidden) setText(m.level, P('Lv {0}', [row.level]));
      const arrow = look.direction && row.arrow != null && row.arrow >= 0;
      m.dir.hidden = !arrow;
      if (arrow) {
        m.arrow.style.transform = 'rotate(' + row.arrow + 'deg)';
        setText(m.metres, P('{0} m', [row.metres]));
      }
      const chip = chipFor(row);
      m.chip.hidden = !chip;
      if (chip) {
        setText(m.chip, chip[0]);
        m.chip.classList.toggle('is-red', chip[1]);
      }
      m.sword.hidden = !(look.combatState && row.combat && row.state === 'active' && !chip);
      setHealth(m, row.health);
      setBar(m.magicka, row.magicka);
      setBar(m.stamina, row.stamina);
      const damage = look.damageLine && Array.isArray(row.damage) ? row.damage : null;
      m.damage.hidden = !damage;
      if (damage) {
        m.damage.replaceChildren();
        const kills = window.DovahHubI18n ? DovahHubI18n.count(damage[1], 's_3b7602d68a48', 's_98327262ea9c') : format(damage[1] === 1 ? '{0} kill' : '{0} kills', [damage[1]]);
        [P('{0} dealt', [damage[0]]), kills, P('{0}/s', [damage[2]])].forEach(function (part, i) {
          if (i) m.damage.appendChild(el('span', 'pc-dot', '&#9670;'));
          const span = el('span');
          setText(span, part);
          m.damage.appendChild(span);
        });
      }
      m.last = row;
    }

    function subLine(row) {
      let s = subs.get(row.id);
      if (!s) {
        const e = el('div', 'pc-sub', (row.kind === 'mount' ? ICON.horse : ICON.summon) + '<span></span><div class="pc-bar h"><i></i></div><em></em>');
        s = { element: e, name: e.querySelector('span'), fill: e.querySelector('i'), seconds: e.querySelector('em') };
        subs.set(row.id, s);
      }
      if (s.name.textContent !== row.name) s.name.textContent = row.name;
      setBar(s.fill, row.health);
      if (row.seconds != null && row.seconds >= 0) setText(s.seconds, P('{0}s', [row.seconds]));
      else s.seconds.textContent = '';
      return s.element;
    }

    // Draws the frame at a size, with a_trim more members folded than native folded (the hard limit's last step).
    function draw(size, trim) {
      card.classList.remove('pc--full', 'pc--compact', 'pc--minimal');
      card.classList.add('pc--' + size);
      card.classList.toggle('pc--h', !!look.horizontal);
      card.classList.toggle('pc--v', !look.horizontal);
      card.classList.toggle('no-faces', !look.portraits);
      card.classList.toggle('is-idle', !!frame.idle);
      setText(parts.title, P('Party'));
      parts.count.textContent = frame.count > 0 ? String(frame.count) : '';
      parts.fight.hidden = !(frame.fight && look.combatState);
      if (!parts.fight.hidden) setText(parts.fightText, P('In combat'));

      // Fold healthy members first, then keep any excess danger rows as flashing pips. Never fold the player.
      let order = (frame.order || []).filter(id => rows.has(id));
      const folded = [];
      for (let n = 0; n < trim && order.length > 1; n++) {
        let at = -1;
        for (let i = order.length - 1; i >= 0; i--) {
          const row = rows.get(order[i]);
          if (row.kind === 'player') continue;
          if (at < 0) at = i;
          if (row.state !== 'down' && !row.low) { at = i; break; }
        }
        if (at < 0) break;
        folded.unshift(rows.get(order[at]));
        order = order.slice(0, at).concat(order.slice(at + 1));
      }
      const shown = new Set(order);
      order.forEach(function (id, index) {
        const m = memberParts(id);
        updateMember(m, rows.get(id));
        const at = parts.list.children[index];
        if (m.element !== at) parts.list.insertBefore(m.element, at || null);
        m.subs.replaceChildren();
      });
      members.forEach(function (m, id) {
        if (!shown.has(id)) { m.element.remove(); if (!rows.has(id)) members.delete(id); }
      });
      // summons and horses under their owner; the player's, with no row of the player's, on lines of their own
      parts.alone.replaceChildren();
      const lines = new Set();
      rows.forEach(function (row) {
        if (row.kind !== 'summon' && row.kind !== 'mount') return;
        const owner = members.get(row.owner);
        if (owner && shown.has(row.owner)) owner.subs.appendChild(subLine(row));
        else if (!rows.has(row.owner) || rows.get(row.owner).kind === 'player') parts.alone.appendChild(subLine(row));
        else return;
        lines.add(row.id);
      });
      subs.forEach(function (s, id) { if (!lines.has(id)) { s.element.remove(); if (!rows.has(id)) subs.delete(id); } });
      parts.alone.hidden = !parts.alone.children.length;

      const more = folded.map(r => ({ id: r.id, name: r.name, health: r.health, danger: r.state === 'down' || !!r.low })).concat(frame.more || []);
      parts.more.hidden = !more.length;
      if (more.length) {
        setText(parts.moreLabel, P('+{0} more', [more.length]));
        parts.pips.replaceChildren();
        more.forEach(function (one) { parts.pips.appendChild(el('span', 'pc-pip b' + band(one.health) + (one.danger ? ' is-danger' : ''))); });
        parts.moreNames.textContent = more.map(one => one.name).join(', ');
      }
      const away = frame.away || [];
      parts.away.hidden = !away.length;
      if (away.length) {
        setText(parts.awayLabel, P('Away: {0}', [away.length]));
        const names = away.map(function (one) {
          const chip = chipFor({ activity: one.activity });
          return chip ? one.name + ' (' + String(chip[0]) + ')' : one.name;
        });
        parts.awayNames.textContent = names.join(', ');
      }
      card.style.setProperty('--pc-columns', String(Math.max(1, Math.min(5, order.length || 1))));
    }

    function screen() {
      const r = options.screen ? options.screen() : null;
      return r || { width: window.innerWidth, height: window.innerHeight };
    }

    // Draws, then keeps within the hard limit and puts the card at its place.
    let fit = 1;
    function layout() {
      card.style.setProperty('--pc-scale', String((look.scale || 100) / 100));
      const fill = Math.max(0.3, Math.min(1, (look.opacity || 90) / 100));
      card.style.setProperty('--pc-fill', String(fill));
      card.style.setProperty('--pc-ink', String(Math.min(1, fill / 0.6)));
      const start = Math.max(0, SIZES.indexOf(frame.size));
      let size = SIZES[start], trim = 0;
      draw(size, 0);
      if (!options.place) return;
      const s = screen();
      const over = () => card.offsetHeight > s.height * 0.45 + 0.5 || card.offsetWidth > s.width * 0.6 + 0.5;
      for (let i = start + 1; over() && i < SIZES.length; i++) {
        size = SIZES[i];
        draw(size, 0);
      }
      while (over() && trim < (frame.order || []).length) {
        trim += 1;
        draw(size, trim);
      }
      // A single protected row, its summons or a long translation may still exceed the limit.
      fit = Math.min(1, s.width * 0.6 / Math.max(1, card.offsetWidth), s.height * 0.45 / Math.max(1, card.offsetHeight));
      const at = place(look, card.offsetWidth * fit, card.offsetHeight * fit, s.width, s.height);
      card.style.transformOrigin = '0 0';
      card.style.transform = 'translate(' + Math.round(at.left) + 'px,' + Math.round(at.top) + 'px) scale(' + fit + ')';
      // Told only while it shows, and again after each time it was hidden: native may not be listening when the page
      // first loads, and a hidden card wants no faces.
      if (card.hidden) { drawn = ''; return; }
      const report = size + ' ' + s.width + 'x' + s.height;
      if (report !== drawn && options.onDrawn) {
        drawn = report;
        options.onDrawn({ size: size, width: s.width, height: s.height });
      }
    }

    function hasAnything() {
      for (const row of rows.values()) {
        if ((row.kind === 'summon' || row.kind === 'mount') && !rows.has(row.owner)) return true;
      }
      return (frame.order || []).some(id => rows.has(id)) || (frame.more || []).length > 0 || (frame.away || []).length > 0;
    }

    const api = {
      element: card,
      settings: function (next) {
        look = Object.assign({}, DEFAULT_LOOK, next || {});
        if (look.language && window.DovahHubI18n && DovahHubI18n.getLanguage() !== look.language) {
          DovahHubI18n.setLanguage(look.language, false).then(layout);
        }
        layout();
      },
      look: function () { return Object.assign({}, look); },
      patch: function (patch) {
        if (!patch) return;
        if (patch.reset) {
          rows.clear();
          frame = Object.assign({}, EMPTY_FRAME);
        }
        (patch.rows || []).forEach(function (row) { if (row && row.id != null) rows.set(row.id, row); });
        (patch.removed || []).forEach(function (id) { rows.delete(id); });
        if (patch.frame) frame = Object.assign({}, EMPTY_FRAME, patch.frame);
        card.hidden = !hasAnything();
        layout();
      },
      // DHUB-201's call: the whole list of followers at once, as { id, name, portrait, health, magicka, stamina }.
      replace: function (followers) {
        const list = Array.isArray(followers) ? followers : [];
        api.patch({ reset: true, rows: list.map(f => ({ id: f.id, kind: 'member', name: f.name, health: f.health, magicka: f.magicka, stamina: f.stamina,
          state: 'active', face: f.portrait || '' })), frame: { order: list.map(f => f.id), count: list.length, size: 'full' } });
      },
      imageData: function (path, dataUrl) {
        members.forEach(function (m) {
          if (m.picture !== path || !m.waiting) return;
          m.waiting = false;
          if (dataUrl) m.image.src = dataUrl;
        });
      },
      dispose: function () {
        window.removeEventListener('resize', layout);
        members.forEach(m => clearTimeout(m.healTimer));
      },
      relayout: layout,
      rect: function () { return card.getBoundingClientRect(); },
      size: function () { return { width: card.offsetWidth * fit, height: card.offsetHeight * fit }; }
    };
    if (options.place) window.addEventListener('resize', layout);
    return api;
  }

  window.DovahPartyCard = { create: create, place: place, fromRect: fromRect, presets: PRESETS, anchors: ANCHORS, defaults: DEFAULT_LOOK };
}());
