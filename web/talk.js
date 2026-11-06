/* What they told you: lines the selected person has said, read by native from the
   subtitles. Text goes in with textContent. */
(function () {
  'use strict';
  const $ = function (id) { return document.getElementById(id); };
  const copy = document.querySelector('#person-detail-panel .hearth-companion-copy');
  const section = $('person-talk');
  const LABELS = { conversation: DovahHubI18n.message("s_9a847ba82bbf"), quest: DovahHubI18n.message("s_1defd1949b9d"), rumour: DovahHubI18n.message("s_30beea2b05a2"), greeting: DovahHubI18n.message("s_9c983d4eabe9"), chatter: DovahHubI18n.message("s_ff11f0da0a4c"), overheard: DovahHubI18n.message("s_68c175e115c1") };
  let view = 'profile';
  let current = null;
  let data = null;
  let filter = 'all';
  let search = '';

  function el(tag, cls, text) {
    const n = document.createElement(tag);
    if (cls) n.className = cls;
    if (text !== undefined) DovahHubI18n.setText(n, text);
    return n;
  }

  function request() {
    if (view !== 'talk' || !current) return;
    if (typeof window.dovahhubGetTalk === 'function') window.dovahhubGetTalk(JSON.stringify({ id: current.id }));
  }

  function setView(next) {
    view = next;
    copy.classList.toggle('is-talk', view === 'talk');
    section.hidden = view !== 'talk';
    document.querySelectorAll('[data-person-view]').forEach(function (chip) {
      const on = chip.dataset.personView === view;
      chip.classList.toggle('is-selected', on);
      chip.setAttribute('aria-pressed', on ? 'true' : 'false');
    });
    if (view === 'talk') { render(); request(); }
  }

  function note(text) {
    DovahHubI18n.setText($('talk-summary'), '');
    $('talk-first').replaceChildren();
    $('talk-lines').replaceChildren(el('p', 'hearth-detail-note', text));
  }

  function render() {
    if (!current) { note(DovahHubI18n.message("s_d4614f5eab1f")); return; }
    if (!data || data.key !== current.id) { note(DovahHubI18n.message("s_e1e71cdc87d3")); return; }
    if (!data.available) { note(DovahHubI18n.message("s_45ec2c8d2441")); return; }
    const p = data.person;
    if (!p || !p.total) { note(DovahHubI18n.message("s_d4b665b13bec", [current.name])); return; }

    const kinds = p.kinds || {};
    const parts = Object.keys(LABELS).filter(function (k) { return kinds[k]; }).map(function (k) { return kinds[k] + ' ' + LABELS[k].toLowerCase(); });
    DovahHubI18n.setText($('talk-summary'), DovahHubI18n.message("s_2ca1d21d7f6b", [p.total === 1 ? DovahHubI18n.phrase('{0} line', [p.total]) : DovahHubI18n.phrase('{0} lines', [p.total]), parts.length ? ' · ' + parts.join(' · ') : '']));

    const first = $('talk-first');
    first.replaceChildren();
    if (p.first) {
      first.append(el('div', 'hearth-detail-kicker', DovahHubI18n.message("s_71781cc83c79")));
      const quote = el('blockquote', 'wf-talk-line wf-talk-line--first');
      quote.append(el('q', '', p.first.text), el('div', 'wf-talk-meta', [DovahHubI18n.native(p.first.date), p.first.place].filter(Boolean).join(' · ')));
      first.appendChild(quote);
    }

    const list = $('talk-lines');
    list.replaceChildren();
    const needle = search.trim().toLocaleLowerCase();
    const shown = p.lines.filter(function (line) {
      if (filter !== 'all' && line.kind !== filter) return false;
      return !needle || line.text.toLocaleLowerCase().includes(needle);
    });
    if (!shown.length) list.appendChild(el('p', 'hearth-detail-note', DovahHubI18n.message("s_9f85767365ab")));
    shown.forEach(function (line) {
      const quote = el('blockquote', 'wf-talk-line wf-talk-line--' + line.kind);
      quote.appendChild(el('q', '', line.text));
      const meta = [DovahHubI18n.native(line.date), line.place, LABELS[line.kind] || ''].filter(Boolean);
      if (line.count > 1) meta.push(DovahHubI18n.phrase('said {0} times', [line.count]));
      quote.appendChild(el('div', 'wf-talk-meta', meta.join(' · ')));
      list.appendChild(quote);
    });
  }

  document.querySelectorAll('[data-person-view]').forEach(function (chip) {
    chip.addEventListener('click', function () { setView(chip.dataset.personView); });
  });
  document.querySelectorAll('[data-talk-filter]').forEach(function (chip) {
    chip.addEventListener('click', function () {
      filter = chip.dataset.talkFilter;
      document.querySelectorAll('[data-talk-filter]').forEach(function (c) { c.classList.toggle('is-selected', c === chip); });
      render();
    });
  });
  $('talk-search').addEventListener('input', function () { search = $('talk-search').value; render(); });

  // From showPersonDetails, whenever the selected person changes.
  window.dovahhubTalkPerson = function (person) {
    const changed = !current || !person || current.id !== person.id;
    current = person || null;
    if (changed) { data = null; search = ''; $('talk-search').value = ''; }
    if (view === 'talk') { render(); if (changed) request(); }
  };
  window.dovahhubSetTalk = function (next) {
    if (!next || typeof next !== 'object' || !current || next.key !== current.id) return;
    data = next;
    render();
  };
  window.dovahhubTalkReset = function () { data = null; if (view === 'talk') render(); };
}());
