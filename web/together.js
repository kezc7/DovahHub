/* Together: the player's history with the selected companion. Native records it; this only
   shows it. Text goes in with textContent. */
(function () {
  'use strict';
  const $ = function (id) { return document.getElementById(id); };
  const copy = document.querySelector('#companion-detail-panel .hearth-companion-copy');
  const section = $('companion-together');
  let view = 'profile';
  let current = null;
  let data = null;
  let filter = 'all';

  function el(tag, cls, text) {
    const n = document.createElement(tag);
    if (cls) n.className = cls;
    if (text !== undefined) DovahHubI18n.setText(n, text);
    return n;
  }
  const P = DovahHubI18n.phrase, N = DovahHubI18n.native;
  function number(n) { return Number.isFinite(n) ? Math.round(n).toLocaleString('en-US') : '0'; }

  function request() {
    if (view !== 'together' || !current) return;
    if (typeof window.dovahhubGetTogether === 'function') window.dovahhubGetTogether(JSON.stringify({ id: current.id }));
  }

  function setView(next) {
    view = next;
    copy.classList.toggle('is-together', view === 'together');
    copy.parentElement.classList.toggle('is-together', view === 'together');
    section.hidden = view !== 'together';
    document.querySelectorAll('[data-companion-view]').forEach(function (chip) {
      const on = chip.dataset.companionView === view;
      chip.classList.toggle('is-selected', on);
      chip.setAttribute('aria-pressed', on ? 'true' : 'false');
    });
    if (view === 'together') { render(); request(); }
  }

  function message(text) {
    DovahHubI18n.setText($('together-since'), '');
    $('together-stats').replaceChildren();
    DovahHubI18n.setText($('together-extra'), '');
    $('together-moments').replaceChildren(el('p', 'hearth-detail-note', text));
  }

  function render() {
    if (!current) { message(DovahHubI18n.message("s_54b7cb199c55")); return; }
    if (!data || data.key !== current.id) { message(DovahHubI18n.message("s_010262ca75b4")); return; }
    if (!data.available) { message(DovahHubI18n.message("s_0fb5eae2f5e0")); return; }
    const c = data.companion;
    if (!c) { message(DovahHubI18n.message("s_1804206adf10", [current.name])); return; }

    const since = $('together-since');
    since.replaceChildren();
    since.append(DovahHubI18n.textNode(DovahHubI18n.message("s_571bec9d8f6e")), el('b', '', (N(c.since.date) || DovahHubI18n.message("s_fd92cc8545a9"))));
    if (c.since.place) since.append(' · ' + c.since.place);

    const stats = $('together-stats');
    stats.replaceChildren();
    [[P('Days together'), c.daysTogether], [P('Foes defeated'), c.foes], [P('Dragons'), c.dragons], [P('Places found'), c.places], [P('Quests'), c.quests]].forEach(function (pair) {
      const box = el('div', 'wf-together-stat');
      box.append(el('b', '', number(pair[1])), el('span', '', pair[0]));
      stats.appendChild(box);
    });

    const extra = $('together-extra');
    extra.replaceChildren();
    if (c.favouritePlace) extra.append(DovahHubI18n.textNode(DovahHubI18n.message("s_60dc732346b7")), el('b', '', c.favouritePlace.name), DovahHubI18n.textNode(c.favouritePlace.count === 1 ? P(' · {0} visit', [number(c.favouritePlace.count)]) : P(' · {0} visits', [number(c.favouritePlace.count)])));
    if (c.favouritePlace && c.mostFought) extra.append('   ·   ');
    if (c.mostFought) extra.append(DovahHubI18n.textNode(DovahHubI18n.message("s_d20085338e3e")), el('b', '', c.mostFought.name), ' · ' + number(c.mostFought.count));
    if (c.gifts) extra.append(DovahHubI18n.textNode(DovahHubI18n.message("s_2c128ae6d1dc", [DovahHubI18n.join([c.favouritePlace || c.mostFought ? '   ·   ' : '', c.gifts === 1 ? P('{0} gift', [number(c.gifts)]) : P('{0} gifts', [number(c.gifts)])])])));

    const list = $('together-moments');
    list.replaceChildren();
    const shown = c.moments.filter(function (m) {
      return filter === 'all' || (filter === 'firsts' && m.first) || (filter === 'gifts' && m.kind === 'gift');
    });
    if (!shown.length) list.appendChild(el('p', 'hearth-detail-note', filter === 'all' ? DovahHubI18n.message("s_85edb1db6d74") : DovahHubI18n.message("s_b5ad26f922b3")));
    shown.forEach(function (m) {
      const row = el('div', 'wf-together-moment' + (m.first ? ' is-first' : ''));
      row.append(el('div', 'wf-together-when', (N(m.date) || '')));
      const what = el('div', 'wf-together-what', N(m.text));
      if (m.first) what.appendChild(el('span', 'wf-together-tag', DovahHubI18n.message("s_916a78d701de")));
      else if (m.kind === 'gift') what.appendChild(el('span', 'wf-together-tag', DovahHubI18n.message("s_8d0a32ed6339")));
      row.appendChild(what);
      if (m.place) row.appendChild(el('div', 'wf-together-where', m.place));
      list.appendChild(row);
    });
    DovahHubI18n.setText($('together-note'), (c.withYou ? DovahHubI18n.message("s_898652516e50", [c.name]) : DovahHubI18n.message("s_956fd101100c", [c.name])));
  }

  document.querySelectorAll('[data-companion-view]').forEach(function (chip) {
    chip.addEventListener('click', function () { setView(chip.dataset.companionView); });
  });
  document.querySelectorAll('[data-together-filter]').forEach(function (chip) {
    chip.addEventListener('click', function () {
      filter = chip.dataset.togetherFilter;
      document.querySelectorAll('[data-together-filter]').forEach(function (c) { c.classList.toggle('is-selected', c === chip); });
      render();
    });
  });

  // From showCompanionDetails, whenever the selected companion changes.
  window.dovahhubTogetherCompanion = function (companion) {
    const changed = !current || !companion || current.id !== companion.id;
    current = companion || null;
    if (changed) data = null;
    if (view === 'together') { render(); if (changed) request(); }
  };
  window.dovahhubSetTogether = function (next) {
    if (!next || typeof next !== 'object' || !current || next.key !== current.id) return;
    data = next;
    render();
  };
  // A save loaded or DovahHub closed: nothing from the old save stays.
  window.dovahhubTogetherReset = function () { data = null; if (view === 'together') render(); };
}());
