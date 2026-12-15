/* DovahMenu: an alphabetical list of the mods it can open, then other mods' hotkeys grouped by mod (DMN-35), with the
   player's pinned rows at the top (DMN-59).
   Up/down (the d-pad, the stick) or the mouse picks a row, wrapping round at the ends (DMN-55); Tab and Shift+Tab hop
   between the groups; Enter, A or a click opens the mod or presses the hotkey. On a mod or hotkey row, Right moves
   along its buttons (Pin, then Hide) and Left back; Enter presses the focused one. Esc or B closes. The plugin sends
   the lists, the pins, the hidden mods, the language and the device in use; the page sends back "open <id>",
   "hotkey <id>", "hide <id>\n1|0", "hidemod <id>\n1|0", "pin <mod|hotkey>:<id>\n1|0", "input mouse" (the mouse took
   over) and "close". DHUB-214: a page only Magelight's own list opens (opensFrom "pageUp") is a mod row that says so;
   picking it shows where to open it and sends nothing. */
(() => {
  'use strict';
  const $ = id => document.getElementById(id);
  const catalogues = window.DovahMenuLocales || { en: {} };
  let entries = [], hotkeys = [], pinned = [], hiddenMods = new Set(), locale = 'en', selected = 0, message = '', messageValues = null;
  let showHidden = false, showHiddenMods = false;
  // DHUB-214: the mods whose settings DovahHub's Mods tab reads (lower-case entry ids): their rows get "Settings"
  let settingsFor = new Set();
  let action = null;  // the focused button of the selected row (an index into its actions), or null for the row itself

  const t = (key, values) => {
    const text = (catalogues[locale] || {})[key] || (catalogues.en || {})[key] || key;
    return values ? text.replace(/\{(\w+)\}/g, (all, name) => (name in values ? String(values[name]) : all)) : text;
  };
  const lower = s => String(s || '').toLowerCase();
  // A mod's name in DovahMenu's language: its dovahmenu.json may give one per language ({"en": ..., "fr": ...});
  // the exact code first, then its language ("zh" for zh-CN), then the plain name.
  function nameOf(e) {
    const map = e.names;
    if (map && typeof map === 'object') {
      const code = lower(locale), keys = Object.keys(map), pick = k => keys.find(key => lower(key) === k);
      const hit = pick(code) || pick(code.split('-')[0]);
      if (hit && typeof map[hit] === 'string' && map[hit]) return map[hit];
    }
    return e.name || e.id;
  }
  function send(name, argument) {
    if (!window.magelight || typeof window.magelight.send !== 'function') return false;
    try { window.magelight.send(name, argument === undefined ? '' : String(argument)); return true; } catch (_) { return false; }
  }

  // DMN-59: a row's pin key, as [Pinned] spells it.
  const pinKey = item => item.kind === 'mod' ? 'mod:' + lower(item.entry.id) : 'hotkey:' + lower(item.key.id);
  const modHidden = e => hiddenMods.has(lower(e.id));
  // DHUB-214: nothing DovahMenu does opens it; the player opens it from Magelight's list (PageUp).
  const pageUpOnly = e => !!e && e.opensFrom === 'pageUp';
  // A row id as the row it stands for, wherever it is: "pin:mod:x" and "x" are the same mod.
  const rowKey = id => id.startsWith('pin:') ? id.slice(4) : id.startsWith('hotkey:') ? 'hotkey:' + lower(id.slice(7)) :
    id.endsWith(':more') ? id : 'mod:' + lower(id);

  // What the selection moves over, in screen order: the pinned rows, the mods (the hidden ones only while shown, then
  // the row that shows or hides them), then each shown hotkey, then the row that shows or hides the hidden ones.
  function items() {
    const list = [];
    const pins = new Set();
    pinned.forEach(key => {
      const kind = key.startsWith('mod:') ? 'mod' : 'key';
      const id = key.slice(key.indexOf(':') + 1);
      const entry = kind === 'mod' ? entries.find(e => lower(e.id) === id) : null;
      const hotkey = kind === 'key' ? hotkeys.find(k => lower(k.id) === id) : null;
      if (!entry && !hotkey) return;  // a pinned mod that isn't installed now: left out, kept in the INI
      pins.add(key);
      list.push(kind === 'mod' ? { kind, id: 'pin:' + key, entry, pinned: true } : { kind, id: 'pin:' + key, key: hotkey, pinned: true });
    });
    entries.forEach(e => {
      if (pins.has('mod:' + lower(e.id))) return;
      if (!modHidden(e) || showHiddenMods) list.push({ kind: 'mod', id: e.id, entry: e, hidden: modHidden(e) });
    });
    if (entries.some(modHidden)) list.push({ kind: 'moremods', id: 'mods:more' });
    hotkeys.forEach(k => {
      if (pins.has('hotkey:' + lower(k.id))) return;
      if (!k.hidden || showHidden) list.push({ kind: 'key', id: 'hotkey:' + k.id, key: k, hidden: !!k.hidden });
    });
    if (hotkeys.some(k => k.hidden)) list.push({ kind: 'more', id: 'hotkeys:more' });
    return list;
  }
  const current = () => items()[selected];
  // The buttons a row has, in Right order: Settings (DHUB-214, a mod DovahHub's Mods tab has settings for), Pin (Unpin
  // on a pinned row), then Hide (Unhide on a hidden one).
  const actionsOf = item => !item || (item.kind !== 'mod' && item.kind !== 'key') ? [] :
    (item.kind === 'mod' && settingsFor.has(lower(item.entry.id)) ? ['modSettings'] : [])
      .concat([item.pinned ? 'unpin' : 'pin', item.hidden ? 'unhide' : 'hide']);

  function setPad(pad) {
    document.documentElement.dataset.meridianInput = pad ? 'gamepad' : 'keyboard';  // the kit's ring follows it
    $('open-glyph').textContent = pad ? 'A' : 'Enter';
    $('close-glyph').textContent = pad ? 'B' : 'Esc';
  }
  function translate() {
    document.documentElement.lang = locale;
    document.querySelectorAll('[data-i18n]').forEach(el => { el.textContent = t(el.dataset.i18n); });
    document.querySelectorAll('[data-label]').forEach(el => el.setAttribute('aria-label', t(el.dataset.label)));
  }
  // The prompts follow the selection: what Enter does there, and where Right (or Left) goes.
  function prompts() {
    const item = current();
    const acts = actionsOf(item);
    const plain = item && item.kind === 'mod' && pageUpOnly(item.entry) ? 'pageUp.how' : !item || item.kind === 'mod' ? 'open' : item.kind === 'key' ? 'press' :
      (item.kind === 'more' ? showHidden : showHiddenMods) ? 'hide' : 'unhide';
    $('open-label').textContent = t(action === null ? plain : acts[action]);
    $('open-prompt').disabled = !item;
    const side = $('hide-prompt');
    side.hidden = !acts.length;
    if (acts.length) {
      const right = action === null || action < acts.length - 1;
      $('hide-glyph').textContent = right ? '→' : '←';
      $('hide-label').textContent = t(right ? acts[action === null ? 0 : action + 1] : acts[action - 1]);
    }
  }

  function el(tag, className, text) {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (text !== undefined) node.textContent = text;
    return node;
  }
  // The row's buttons. Their words come from CSS (data-label), so a row's text stays its name.
  function buttons(row, item, index) {
    actionsOf(item).forEach((name, i) => {
      const b = el('button', 'row-act' + (name === 'hide' || name === 'unhide' ? ' hotkey-hide' : ''));
      b.type = 'button';
      b.tabIndex = -1;
      b.dataset.act = name;
      b.dataset.label = t(name);
      b.setAttribute('aria-label', t(name));
      b.addEventListener('click', ev => { ev.stopPropagation(); select(index, false); action = i; perform(); });
      row.append(b);
    });
  }
  function modRow(item, index) {
    const row = el('div', 'dv-row mod' + (item.hidden ? ' is-hidden' : ''));
    row.setAttribute('role', 'option');
    row.dataset.id = item.id;
    row.dataset.index = index;
    if (item.pinned) row.append(el('span', 'pin', ''));
    if (pageUpOnly(item.entry)) {
      // The hotkey rows' two lines: its name, then where it opens.
      const text = el('span', 'hotkey-text');
      text.append(el('span', 'name', nameOf(item.entry)), el('span', 'hotkey-shared', t('pageUp.note')));
      row.append(text);
    } else {
      row.append(el('span', 'name', nameOf(item.entry)));
    }
    buttons(row, item, index);
    return row;
  }
  function keyRow(item, index) {
    const k = item.key;
    const row = el('div', 'dv-row hotkey' + (item.hidden ? ' is-hidden' : ''));
    row.setAttribute('role', 'option');
    row.dataset.id = item.id;
    row.dataset.index = index;
    if (item.pinned) row.append(el('span', 'pin', ''));
    const text = el('span', 'hotkey-text');
    const label = el('span', 'hotkey-label', k.label);
    if (item.pinned) label.append(el('span', 'from', k.mod));
    text.append(label);
    if (Array.isArray(k.shared) && k.shared.length) text.append(el('span', 'hotkey-shared', t('hotkeys.shared', { who: k.shared.join(', ') })));
    row.append(text, el('span', 'dv-keycap hotkey-key', k.key));
    buttons(row, item, index);
    return row;
  }
  function section(name, first) {
    const head = el('div', 'section' + (first ? ' first' : ''), t(name));
    head.setAttribute('role', 'presentation');
    head.dataset.section = name;
    return head;
  }
  function render() {
    const list = $('list');
    list.replaceChildren();
    const all = items();
    if (!entries.length) list.append(el('div', 'empty', t('empty')));
    const hasPins = all.some(i => i.pinned);
    if (hasPins) list.append(section('pinned', true));
    let place = hasPins ? 'pinned' : 'mods';
    let group = null;
    all.forEach((item, index) => {
      let row;
      if (place === 'pinned' && !item.pinned) {
        place = 'mods';
        if (entries.length) list.append(section('mods'));
      }
      if (item.kind === 'mod') {
        row = modRow(item, index);
      } else if (item.kind === 'moremods') {
        row = el('div', 'dv-row more', showHiddenMods ? t('hotkeys.hideHidden') : t('hotkeys.showHidden', { count: entries.filter(modHidden).length }));
      } else if (item.pinned) {
        row = keyRow(item, index);
      } else {
        if (group === null) {
          list.append(section('hotkeys'));
          if (item.kind === 'key') list.append(el('div', 'section-note', t('hotkeys.about')));
        }
        if (item.kind === 'key') {
          if (item.key.mod !== group) {
            group = item.key.mod;
            const name = el('div', 'group', group);
            name.setAttribute('role', 'presentation');
            // DMN-61: a group the player wrote in DovahHub-Menu.ini says so.
            if (hotkeys.some(k => k.mod === group && k.custom)) name.append(el('span', 'from', t('custom.from')));
            list.append(name);
          }
          row = keyRow(item, index);
        } else {
          group = group || '';
          row = el('div', 'dv-row more', showHidden ? t('hotkeys.hideHidden') : t('hotkeys.showHidden', { count: hotkeys.filter(k => k.hidden).length }));
        }
      }
      if (!row.dataset.id) {
        row.setAttribute('role', 'option');
        row.dataset.id = item.id;
        row.dataset.index = index;
      }
      const at = index;
      row.addEventListener('mouseenter', () => select(at, false, false));
      // DMN-48: a click on the row itself opens or presses it, even if one of its buttons had the focus.
      row.addEventListener('click', () => { select(at, false, true); activate('click'); });
      list.append(row);
    });
    $('message').textContent = message ? t(message, messageValues || undefined) : '';
    overview();
    mark();
  }
  // DMN-58: how many mods and hotkeys there are, and whether more rows are below the fold.
  function overview() {
    const mods = entries.filter(e => !modHidden(e)).length;
    const keys = hotkeys.filter(k => !k.hidden).length;
    const line = $('overview');
    if (!line) return;
    line.replaceChildren();
    const part = text => { const s = el('span', 'part'); s.textContent = text; return s; };
    line.append(part(t('overview.mods', { count: mods })));
    const list = $('list');
    const head = list.querySelector('[data-section="hotkeys"]');
    const view = list.clientHeight || 0;
    const below = !!head && view > 0 && head.offsetTop - list.offsetTop >= list.scrollTop + view;
    if (keys) {
      line.append(el('span', 'sep'), part(t(below ? 'overview.below' : 'overview.hotkeys', { count: keys })));
      const jump = el('span', 'jump');
      jump.append(el('span', 'dv-keycap', 'Tab'), document.createTextNode(t('overview.jump')));
      line.append(el('span', 'sep jump'), jump);
    }
    const more = view > 0 && list.scrollTop + view < list.scrollHeight - 2;
    list.classList.toggle('more-below', more);
    const hint = $('below');
    if (hint) {
      hint.hidden = !more;
      hint.textContent = more ? (below ? t('hotkeys') : t('more.below')) : '';
    }
  }
  function mark() {
    const acts = actionsOf(current());
    if (action !== null && action >= acts.length) action = null;
    document.querySelectorAll('#list .dv-row').forEach((row, i) => {
      const on = i === selected;
      const acting = on && action !== null;
      row.classList.toggle('is-selected', on && !acting);
      row.classList.toggle('dv-focused', on && !acting);
      row.classList.toggle('act-focused', acting);
      row.querySelectorAll('.row-act').forEach((b, j) => b.classList.toggle('focused', acting && j === action));
      row.setAttribute('aria-selected', String(on));
    });
    prompts();
  }
  function select(index, scroll = true, resetAction = true) {
    const all = items();
    if (!all.length) return;
    const next = Math.max(0, Math.min(all.length - 1, index));
    if (resetAction || next !== selected) action = null;
    selected = next;
    mark();
    if (scroll) document.querySelectorAll('#list .dv-row')[selected]?.scrollIntoView({ block: 'nearest' });
  }
  function toggleHidden(k) {
    send('dovahmenu_hide', k.id + '\n' + (k.hidden ? '0' : '1'));
  }
  // The focused button: pin or unpin (DMN-59), hide or show (DMN-60 for mods, DMN-35 for hotkeys).
  function perform() {
    const item = current();
    const name = actionsOf(item)[action];
    if (!name) return;
    if (name === 'modSettings') {
      send('dovahmenu_settings', item.entry.id);
    } else if (name === 'pin' || name === 'unpin') {
      send('dovahmenu_pin', pinKey(item) + '\n' + (name === 'pin' ? '1' : '0'));
    } else if (item.kind === 'mod') {
      send('dovahmenu_hidemod', item.entry.id + '\n' + (name === 'hide' ? '1' : '0'));
    } else {
      send('dovahmenu_hide', item.key.id + '\n' + (name === 'hide' ? '1' : '0'));
    }
  }
  function activate(how) {
    const item = current();
    if (!item) return;
    if (action !== null) { perform(); return; }
    if (item.kind === 'mod' && pageUpOnly(item.entry)) {
      send('dovahmenu_log', `${how} on ${item.entry.id}: it opens only from Magelight's own list (PageUp)`);
      message = 'pageUp.open';
      messageValues = { name: nameOf(item.entry) };
      render();
    } else if (item.kind === 'mod') {
      send('dovahmenu_log', `${how} on ${item.entry.id}`);
      send('dovahmenu_open', item.entry.id);
    } else if (item.kind === 'key') {
      send('dovahmenu_log', `${how} on hotkey ${item.key.id}`);
      send('dovahmenu_hotkey', item.key.id);
    } else if (item.kind === 'moremods') {
      showHiddenMods = !showHiddenMods;
      render();
      select(items().findIndex(i => i.kind === 'moremods'));
    } else {
      showHidden = !showHidden;
      render();
      select(items().findIndex(i => i.kind === 'more'));
    }
  }
  function close() { send('dovahmenu_close'); }
  // Right: the row's next button; Left: the one before, or the row itself.
  function side(right) {
    const acts = actionsOf(current());
    if (!acts.length) return false;
    if (right) action = action === null ? 0 : Math.min(acts.length - 1, action + 1);
    else if (action === null) return false;
    else action = action === 0 ? null : action - 1;
    mark();
    return true;
  }

  // DMN-55: where each group starts, in screen order: the pins, the mods, each mod's hotkeys, a "Show N hidden" row.
  function groupStarts() {
    const starts = [];
    let last = null;
    items().forEach((item, index) => {
      const group = item.pinned ? 'pinned' : item.kind === 'mod' || item.kind === 'moremods' ? 'mods' : item.kind === 'key' ? 'key:' + item.key.mod : 'more';
      if (group !== last) starts.push(index);
      last = group;
    });
    return starts;
  }
  // Tab: the next group's first row; Shift+Tab: this group's first row, or the one before it. Both wrap.
  function jump(forward) {
    const starts = groupStarts();
    if (!starts.length) return;
    if (forward) {
      const next = starts.find(s => s > selected);
      select(next === undefined ? starts[0] : next);
    } else {
      const back = starts.filter(s => s < selected);
      select(back.length ? back[back.length - 1] : starts[starts.length - 1]);
    }
  }

  document.addEventListener('keydown', ev => {
    const keys = { ArrowDown: 1, ArrowUp: -1, PageDown: 8, PageUp: -8 };
    const last = items().length - 1;
    // DMN-55: Up on the first row goes to the last and Down on the last to the first, on a fresh press only: a held
    // d-pad or arrow stops at the end instead of running round again.
    if (ev.key === 'ArrowDown' && selected >= last && !ev.repeat) { ev.preventDefault(); select(0); }
    else if (ev.key === 'ArrowUp' && selected <= 0 && !ev.repeat) { ev.preventDefault(); select(last); }
    else if (ev.key === 'Tab') { ev.preventDefault(); jump(!ev.shiftKey); }
    else if (ev.key in keys) { ev.preventDefault(); select(selected + keys[ev.key]); }
    else if (ev.key === 'ArrowRight') { if (side(true)) ev.preventDefault(); }
    else if (ev.key === 'ArrowLeft') { if (side(false)) ev.preventDefault(); }
    else if (ev.key === 'Home') { ev.preventDefault(); select(0); }
    else if (ev.key === 'End') { ev.preventDefault(); select(items().length - 1); }
    else if (ev.key === 'Enter') { ev.preventDefault(); activate('Enter'); }
    else if (ev.key === 'Escape') { ev.preventDefault(); close(); }
  });
  // DMN-45: the mouse took over. The plugin is told, so the next pad press switches the prompts back to A / B.
  document.addEventListener('mousemove', () => {
    if (document.documentElement.dataset.meridianInput !== 'gamepad') return;
    setPad(false);
    send('dovahmenu_input', 'mouse');
  });
  $('list').addEventListener('scroll', overview);
  $('open-prompt').addEventListener('click', () => activate('click'));
  $('hide-prompt').addEventListener('click', () => { if (!side($('hide-glyph').textContent === '→')) side(true); });
  $('close-prompt').addEventListener('click', close);

  window.dovahmenu = {
    setState(next) {
      if (!next || typeof next !== 'object') return;
      const was = current() && current().id;
      if (Array.isArray(next.entries)) entries = next.entries.filter(e => e && e.id);
      if (Array.isArray(next.hotkeys)) hotkeys = next.hotkeys.filter(k => k && k.id && k.key);
      if (Array.isArray(next.pinned)) pinned = next.pinned.filter(k => typeof k === 'string').map(lower);
      if (Array.isArray(next.settings)) settingsFor = new Set(next.settings.filter(s => s && typeof s.id === 'string').map(s => lower(s.id)));
      if (Array.isArray(next.hiddenMods)) hiddenMods = new Set(next.hiddenMods.filter(k => typeof k === 'string').map(lower));
      if (typeof next.locale === 'string') locale = catalogues[next.locale] ? next.locale : 'en';
      if (typeof next.pad === 'boolean') setPad(next.pad);
      message = typeof next.message === 'string' ? next.message : '';
      messageValues = next.messageValues && typeof next.messageValues === 'object' ? next.messageValues : null;
      if (!hotkeys.some(k => k.hidden)) showHidden = false;
      if (!entries.some(modHidden)) showHiddenMods = false;
      const all = items();
      // The same row by what it is, not where it is: a row just pinned or unpinned has moved (DMN-59).
      let kept = all.findIndex(i => i.id === was);
      if (kept < 0 && was) kept = all.findIndex(i => rowKey(i.id) === rowKey(was));
      selected = kept >= 0 ? kept : Math.min(selected, Math.max(0, all.length - 1));
      if (kept < 0) action = null;
      translate();
      render();
      document.querySelectorAll('#list .dv-row')[selected]?.scrollIntoView({ block: 'nearest' });
      overview();
    },
    // A save loaded or a new game began: back to the top.
    reset() {
      selected = 0; message = ''; messageValues = null; action = null; showHidden = false; showHiddenMods = false;
      $('list').scrollTop = 0; render();
    },
    setPad
  };
  setPad(false);
  translate();
  render();
  send('dovahmenu_ready');
})();
