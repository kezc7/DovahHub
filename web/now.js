// DHUB-100 (and DHUB-102's quick actions, DHUB-103's sections): the Now page, in a browser only. Native publishes a
// small snapshot a few times a second in combat and once a second otherwise, menu open or not (hub/Now.inc); the
// browser gets the whole snapshot when it connects and what changed after that (window.dovahhubNow). Read-only, except
// the quick actions, which go through native's action queue and say why when they couldn't run.
(function () {
  'use strict';
  const P = function (text, values) { return DovahHubI18n.phrase(text, values); };
  const $ = function (id) { return document.getElementById(id); };
  const route = document.querySelector('[data-route-panel="now"]');
  const tab = document.querySelector('.hearth-route-tab[data-route="now"]');
  let state = { available: false };
  let seen = 0;
  let confirmAction = null;
  let confirmSave = 0;  // DHUB-208: the save the confirm sheet was opened for

  if (document.documentElement.classList.contains('is-web') && tab) tab.hidden = false;

  function el(tag, cls, text) {
    const node = document.createElement(tag);
    if (cls) node.className = cls;
    if (text !== undefined) DovahHubI18n.setText(node, text);
    return node;
  }
  function row(left, right, cls) {
    const node = el('div', 'wf-now__row' + (cls ? ' ' + cls : ''));
    node.append(el('span', '', left), el('span', '', right));
    return node;
  }
  function plain(n) { return (Number(n) || 0).toLocaleString('en-US'); }
  function bar(name, pair, cls) {
    const node = el('div', 'wf-now__bar');
    const fill = el('i', 'wf-now__fill ' + cls);
    const now = pair ? pair[0] : 0, max = pair ? Math.max(1, pair[1]) : 1;
    fill.appendChild(el('i'));
    fill.firstChild.style.width = Math.max(0, Math.min(100, now / max * 100)).toFixed(1) + '%';
    node.append(el('span', '', name), fill, el('b', '', plain(now) + '/' + plain(max)));
    return node;
  }
  function seconds(left) {
    if (left < 0) return '';
    if (left >= 3600) return P('{0} h', [Math.round(left / 3600)]);
    const m = Math.floor(left / 60), s = left % 60;
    return m + ':' + String(s).padStart(2, '0');
  }
  function list(host, items, empty) {
    host.replaceChildren();
    if (!items.length) host.appendChild(el('p', 'wf-now__empty', empty));
    items.forEach(function (item) { host.appendChild(item); });
  }

  function render() {
    if (!route || route.hidden) return;
    const s = state;
    $('now-live').classList.toggle('is-stale', Date.now() - seen > 5000);
    $('now-grid').hidden = s.available === false;
    if (s.available === false) {
      DovahHubI18n.setText($('now-place'), P('Waiting for the game'));
      DovahHubI18n.setText($('now-when'), P('Load a save; this page follows it live.'));
      return;
    }
    DovahHubI18n.setText($('now-place'), s.place || '—');
    DovahHubI18n.setText($('now-when'), [s.hold, [s.time, s.date].filter(Boolean).join(', ')].filter(Boolean).join(' · '));
    list($('now-bars'), [bar(P('Health'), s.health, 'is-health'), bar(P('Magicka'), s.magicka, 'is-magicka'), bar(P('Stamina'), s.stamina, 'is-stamina')], '');
    list($('now-effects'), (s.effects || []).map(function (e) { return row(e.name, seconds(e.left)); }), P('No effects on you.'));
    const states = { following: P('following'), waiting: P('waiting'), down: P('down'), dead: P('dead') };
    list($('now-followers'), (s.followers || []).map(function (f) {
      const left = el('span');
      left.append(el('b', '', f.name), el('small', '', ' ' + (states[f.state] || '')));
      const node = el('div', 'wf-now__row' + (f.state === 'down' || f.state === 'dead' ? ' is-down' : ''));
      node.append(left, el('span', '', f.health ? plain(f.health[0]) + '/' + plain(f.health[1]) : ''));
      return node;
    }), P('Nobody is with you.'));
    const fight = s.fight || {};
    DovahHubI18n.setText($('now-fight-state'), fight.inCombat ? P('in combat') : '');
    list($('now-fight'), fight.dealt === undefined ? [] : [row(P('Damage done'), plain(fight.dealt)), row(P('Taken'), plain(fight.taken)), row(P('Kills'), plain(fight.kills))],
      fight.inCombat ? P('In combat.') : P('Not fighting.'));
    $('now-chronicle-card').hidden = !(s.chronicle && s.chronicle.length);
    list($('now-chronicle'), (s.chronicle || []).slice().reverse().map(function (line) {
      const node = el('div', 'wf-now__line');
      if (line.speaker) node.appendChild(el('b', '', line.speaker + ': '));
      node.appendChild(el('span', '', line.text));
      return node;
    }), '');
    renderActions(s.actions || []);
    renderSections(s.sections || []);
  }

  // ---- DHUB-102: quick actions -------------------------------------------------------------------------------------
  function canAct() {
    if (state.canAct !== undefined) return state.canAct !== false;
    return !(window.__dovahhubWeb && window.__dovahhubWeb.canAct === false);  // this device's Actions, as the page was served
  }
  // Patches come once a second (several in combat), most of them health or effects. The buttons are kept, not rebuilt:
  // each is matched to its action by id and only what changed is touched, so a tap that lands during a patch still
  // clicks, and the pad's highlight (MeridianInput finds it by data-meridian-id) stays where it was.
  function renderActions(actions) {
    actions = (Array.isArray(actions) ? actions : []).filter(function (a) { return a && typeof a === 'object' && a.id !== undefined && a.id !== null; });
    $('now-actions-card').hidden = !actions.length;
    const host = $('now-actions');
    const able = canAct();
    const old = new Map();
    Array.from(host.children).forEach(function (node) { if (node.__nowAction) old.set(node.__nowAction.id, node); else node.remove(); });
    actions.forEach(function (action, index) {
      const key = String(action.id);
      let button = old.get(action.id) || old.get(key);
      old.delete(action.id); old.delete(key);
      if (!button) {
        button = el('button', 'hearth-proof-button');
        button.type = 'button';
        button.addEventListener('click', function () {
          const current = button.__nowAction;
          if (!current || button.disabled) return;
          if (current.confirm) { ask(current); return; }
          run(current, false);
        });
      }
      button.__nowAction = action;
      button.setAttribute('data-meridian-id', 'now-action-' + key);
      button.classList.toggle('is-off', action.available === false);
      if (button.__nowTitle !== action.title) { DovahHubI18n.setText(button, action.title); button.__nowTitle = action.title; }
      const disabled = action.available === false || !able;
      if (button.disabled !== disabled) button.disabled = disabled;
      if (!able) DovahHubI18n.setAttribute(button, 'title', P('Turn on Actions for this device in DovahHub’s Settings.'));
      else if (button.hasAttribute('title')) button.removeAttribute('title');
      if (host.children[index] !== button) host.insertBefore(button, host.children[index] || null);
    });
    old.forEach(function (node) { node.remove(); });
  }
  function currentSave() { return typeof state.save === 'number' ? state.save : 0; }
  function run(action, confirmed, forSave) {
    if (typeof window.dovahhubRemoteAction !== 'function') return;
    // DHUB-199: with the save this page shows, so native can refuse a tap meant for the last save. DHUB-208: a confirmed
    // one goes with the save its sheet was opened for, never a later one.
    const save = typeof forSave === 'number' ? forSave : currentSave();
    window.dovahhubRemoteAction(JSON.stringify({ id: action.id, confirmed: !!confirmed, save: save }));
    notice(P('Sent: {0}. It runs when the game allows it.', [action.title]), true);
  }
  function ask(action) {
    confirmAction = action;
    confirmSave = currentSave();
    DovahHubI18n.setText($('now-confirm-title'), P('{0}?', [action.title]));
    DovahHubI18n.setText($('now-confirm-text'), action.confirmText || P('This can’t be undone from here.'));
    DovahHubI18n.setText($('now-confirm-yes'), action.title);
    $('now-confirm').hidden = false;
  }
  $('now-confirm-yes').addEventListener('click', function () { $('now-confirm').hidden = true; if (confirmAction) run(confirmAction, true, confirmSave); confirmAction = null; });
  $('now-confirm-no').addEventListener('click', function () { $('now-confirm').hidden = true; confirmAction = null; });
  let noticeTimer = 0;
  function notice(text, ok) {
    const node = $('now-notice');
    DovahHubI18n.setText(node, DovahHubI18n.result(text));
    node.classList.toggle('is-warning', ok === false);
    node.hidden = !text;
    clearTimeout(noticeTimer);
    noticeTimer = setTimeout(function () { node.hidden = true; }, 8000);
  }
  window.dovahhubRemoteResult = function (result) { if (result && result.message) notice(result.message, result.ok); };

  // ---- DHUB-103: other mods' "now" sections ------------------------------------------------------------------------
  // Rebuilt only when what they show changed. A row or section that isn't an object (an add-on's slip) is left out,
  // not allowed to stop every render after it.
  let sectionsShown = null;
  function renderSections(sections) {
    sections = (Array.isArray(sections) ? sections : []).filter(function (s) { return s && typeof s === 'object'; });
    let signature;
    try { signature = JSON.stringify(sections); } catch (e) { signature = null; }
    if (signature !== null && signature === sectionsShown) return;
    sectionsShown = signature;
    const host = $('now-sections');
    host.replaceChildren();
    sections.forEach(function (section) {
      const card = el('section', 'hearth-panel wf-now__card' + (section.stale ? ' is-stale' : ''));
      const kicker = el('div', 'hearth-detail-kicker');
      kicker.append(el('span', '', section.title || section.module || ''));
      kicker.appendChild(el('small', '', section.stale ? P('not updated · {0} s', [section.age || 0]) : section.moduleTitle || ''));
      card.appendChild(kicker);
      (Array.isArray(section.rows) ? section.rows : []).forEach(function (r) {
        if (r && typeof r === 'object') card.appendChild(row(r.label === undefined ? '' : r.label, r.value === undefined ? '' : r.value));
      });
      host.appendChild(card);
    });
  }

  window.dovahhubNow = function (patch, full) {
    if (!patch || typeof patch !== 'object') return;
    if (patch.available === false) {
      state = { available: false };
      confirmAction = null;
      $('now-confirm').hidden = true;
    } else {
      if (full) state = {};
      Object.keys(patch).forEach(function (key) {
        if (patch[key] === null) delete state[key];
        else state[key] = patch[key];
      });
      // DHUB-208: a snapshot or patch from another save (a phone reconnecting after a save switch sends a full one with
      // no "not available" first) closes a confirm sheet opened for the last save; nothing is sent.
      if (confirmAction && currentSave() !== confirmSave) {
        confirmAction = null;
        $('now-confirm').hidden = true;
      }
    }
    seen = Date.now();
    render();
  };
  window.dovahhubNowEnter = function () { render(); };
  // API review L8: native says when this device's Actions switch changes (WebAccess.cpp SetDeviceActions).
  window.dovahhubCanActChanged = function () { render(); };
  setInterval(function () { if (route && !route.hidden) $('now-live').classList.toggle('is-stale', Date.now() - seen > 5000); }, 2000);
}());
