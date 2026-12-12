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
  let state = {};
  let seen = 0;
  let confirmAction = null;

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

  function clearLive() {
    DovahHubI18n.setText($('now-place'), P('Waiting for the game'));
    DovahHubI18n.setText($('now-when'), P('Load a save; this page follows it live.'));
    $('now-bars').replaceChildren();
    $('now-effects').replaceChildren();
    $('now-followers').replaceChildren();
    DovahHubI18n.setText($('now-fight-state'), '');
    $('now-fight').replaceChildren();
    $('now-chronicle').replaceChildren();
    $('now-chronicle-card').hidden = true;
    $('now-actions').replaceChildren();
    $('now-actions-card').hidden = true;
    $('now-sections').replaceChildren();
    $('now-confirm').hidden = true;
    confirmAction = null;
    $('now-notice').hidden = true;
    clearTimeout(noticeTimer);
  }

  function render() {
    if (!route || route.hidden) return;
    const s = state;
    $('now-live').classList.toggle('is-stale', Date.now() - seen > 5000);
    if (s.available === false) {
      clearLive();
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
  function renderActions(actions) {
    $('now-actions-card').hidden = !actions.length;
    const host = $('now-actions');
    host.replaceChildren();
    actions.forEach(function (action) {
      const button = el('button', 'hearth-proof-button' + (action.available === false ? ' is-off' : ''), action.title);
      button.type = 'button';
      button.disabled = action.available === false || !canAct();
      if (!canAct()) DovahHubI18n.setAttribute(button, 'title', P('Turn on Actions for this device in DovahHub’s Settings.'));
      button.addEventListener('click', function () {
        if (action.confirm) { ask(action); return; }
        run(action, false);
      });
      host.appendChild(button);
    });
  }
  function run(action, confirmed) {
    if (typeof window.dovahhubRemoteAction !== 'function') return;
    window.dovahhubRemoteAction(JSON.stringify({ id: action.id, confirmed: !!confirmed }));
    notice(P('Sent: {0}. It runs when the game allows it.', [action.title]), true);
  }
  function ask(action) {
    confirmAction = action;
    DovahHubI18n.setText($('now-confirm-title'), P('{0}?', [action.title]));
    DovahHubI18n.setText($('now-confirm-text'), action.confirmText || P('This can’t be undone from here.'));
    DovahHubI18n.setText($('now-confirm-yes'), action.title);
    $('now-confirm').hidden = false;
  }
  $('now-confirm-yes').addEventListener('click', function () { $('now-confirm').hidden = true; if (confirmAction) run(confirmAction, true); confirmAction = null; });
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
  function renderSections(sections) {
    const host = $('now-sections');
    host.replaceChildren();
    sections.forEach(function (section) {
      const card = el('section', 'hearth-panel wf-now__card' + (section.stale ? ' is-stale' : ''));
      const kicker = el('div', 'hearth-detail-kicker');
      kicker.append(el('span', '', section.title || section.module));
      kicker.appendChild(el('small', '', section.stale ? P('not updated · {0} s', [section.age || 0]) : section.moduleTitle || ''));
      card.appendChild(kicker);
      (section.rows || []).forEach(function (r) { card.appendChild(row(r.label, r.value)); });
      host.appendChild(card);
    });
  }

  window.dovahhubNow = function (patch, full) {
    if (!patch || typeof patch !== 'object') return;
    if (full) state = {};
    Object.keys(patch).forEach(function (key) {
      if (patch[key] === null) delete state[key];
      else state[key] = patch[key];
    });
    seen = Date.now();
    render();
  };
  window.dovahhubNowEnter = function () { render(); };
  window.dovahhubNowReset = function () { state = { available: false }; seen = 0; clearLive(); };
  setInterval(function () { if (route && !route.hidden) $('now-live').classList.toggle('is-stale', Date.now() - seen > 5000); }, 2000);
}());
