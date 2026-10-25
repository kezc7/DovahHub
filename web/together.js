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
    if (text !== undefined) n.textContent = text;
    return n;
  }
  function number(n) { return Number.isFinite(n) ? Math.round(n).toLocaleString('en-US') : '0'; }

  function request() {
    if (view !== 'together' || !current) return;
    if (typeof window.dovahhubGetTogether === 'function') window.dovahhubGetTogether(JSON.stringify({ id: current.id }));
  }

  function setView(next) {
    view = next;
    copy.classList.toggle('is-together', view === 'together');
    section.hidden = view !== 'together';
    document.querySelectorAll('[data-companion-view]').forEach(function (chip) {
      const on = chip.dataset.companionView === view;
      chip.classList.toggle('is-selected', on);
      chip.setAttribute('aria-pressed', on ? 'true' : 'false');
    });
    if (view === 'together') { render(); request(); }
  }

  function message(text) {
    $('together-since').textContent = '';
    $('together-stats').replaceChildren();
    $('together-extra').textContent = '';
    $('together-moments').replaceChildren(el('p', 'hearth-detail-note', text));
  }

  function render() {
    if (!current) { message('Choose a companion to see your history together.'); return; }
    if (!data || data.key !== current.id) { message('Reading your history together…'); return; }
    if (!data.available) { message('Load a save to see your history together.'); return; }
    const c = data.companion;
    if (!c) { message('DovahHub starts counting while ' + current.name + ' travels with you. Come back after some adventuring together.'); return; }

    const since = $('together-since');
    since.replaceChildren();
    since.append('Together since ', el('b', '', c.since.date || 'recently'));
    if (c.since.place) since.append(' · ' + c.since.place);

    const stats = $('together-stats');
    stats.replaceChildren();
    [['Days together', c.daysTogether], ['Foes defeated', c.foes], ['Dragons', c.dragons], ['Places found', c.places], ['Quests', c.quests]].forEach(function (pair) {
      const box = el('div', 'wf-together-stat');
      box.append(el('b', '', number(pair[1])), el('span', '', pair[0]));
      stats.appendChild(box);
    });

    const extra = $('together-extra');
    extra.replaceChildren();
    if (c.favouritePlace) extra.append('Favourite place together ', el('b', '', c.favouritePlace.name), ' · ' + number(c.favouritePlace.count) + (c.favouritePlace.count === 1 ? ' visit' : ' visits'));
    if (c.favouritePlace && c.mostFought) extra.append('   ·   ');
    if (c.mostFought) extra.append('Most fought ', el('b', '', c.mostFought.name), ' · ' + number(c.mostFought.count));
    if (c.gifts) extra.append((c.favouritePlace || c.mostFought ? '   ·   ' : '') + number(c.gifts) + (c.gifts === 1 ? ' gift' : ' gifts') + ' from you');

    const list = $('together-moments');
    list.replaceChildren();
    const shown = c.moments.filter(function (m) {
      return filter === 'all' || (filter === 'firsts' && m.first) || (filter === 'gifts' && m.kind === 'gift');
    });
    if (!shown.length) list.appendChild(el('p', 'hearth-detail-note', filter === 'all' ? 'No moments yet.' : 'None of these yet.'));
    shown.forEach(function (m) {
      const row = el('div', 'wf-together-moment' + (m.first ? ' is-first' : ''));
      row.append(el('div', 'wf-together-when', m.date || ''));
      const what = el('div', 'wf-together-what', m.text);
      if (m.first) what.appendChild(el('span', 'wf-together-tag', 'First'));
      else if (m.kind === 'gift') what.appendChild(el('span', 'wf-together-tag', 'Gift'));
      row.appendChild(what);
      if (m.place) row.appendChild(el('div', 'wf-together-where', m.place));
      list.appendChild(row);
    });
    $('together-note').textContent = c.withYou
      ? 'Counted from when DovahHub first saw ' + c.name + ' travelling with you.'
      : c.name + ' isn’t travelling with you right now; the count carries on when they rejoin.';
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
