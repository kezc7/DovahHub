/* What they told you: lines the selected person has said, read by native from the
   subtitles. Text goes in with textContent. */
(function () {
  'use strict';
  const $ = function (id) { return document.getElementById(id); };
  const copy = document.querySelector('#person-detail-panel .hearth-companion-copy');
  const section = $('person-talk');
  const LABELS = { conversation: 'To you', quest: 'Quest', rumour: 'Rumour', greeting: 'Greeting', chatter: 'Chatter', overheard: 'Overheard' };
  let view = 'profile';
  let current = null;
  let data = null;
  let filter = 'all';
  let search = '';

  function el(tag, cls, text) {
    const n = document.createElement(tag);
    if (cls) n.className = cls;
    if (text !== undefined) n.textContent = text;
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
    $('talk-summary').textContent = '';
    $('talk-first').replaceChildren();
    $('talk-lines').replaceChildren(el('p', 'hearth-detail-note', text));
  }

  function render() {
    if (!current) { note('Choose someone to read what they told you.'); return; }
    if (!data || data.key !== current.id) { note('Remembering…'); return; }
    if (!data.available) { note('Load a save to read what people told you.'); return; }
    const p = data.person;
    if (!p || !p.total) { note('Nothing remembered from ' + current.name + ' yet. Lines are kept from the game’s subtitles as people speak, so subtitles need to be on in Skyrim’s settings.'); return; }

    const kinds = p.kinds || {};
    const parts = Object.keys(LABELS).filter(function (k) { return kinds[k]; }).map(function (k) { return kinds[k] + ' ' + LABELS[k].toLowerCase(); });
    $('talk-summary').textContent = p.total + (p.total === 1 ? ' line' : ' lines') + ' remembered' + (parts.length ? ' · ' + parts.join(' · ') : '');

    const first = $('talk-first');
    first.replaceChildren();
    if (p.first) {
      first.append(el('div', 'hearth-detail-kicker', 'First words'));
      const quote = el('blockquote', 'wf-talk-line wf-talk-line--first');
      quote.append(el('q', '', p.first.text), el('div', 'wf-talk-meta', [p.first.date, p.first.place].filter(Boolean).join(' · ')));
      first.appendChild(quote);
    }

    const list = $('talk-lines');
    list.replaceChildren();
    const needle = search.trim().toLocaleLowerCase();
    const shown = p.lines.filter(function (line) {
      if (filter !== 'all' && line.kind !== filter) return false;
      return !needle || line.text.toLocaleLowerCase().includes(needle);
    });
    if (!shown.length) list.appendChild(el('p', 'hearth-detail-note', 'Nothing matches.'));
    shown.forEach(function (line) {
      const quote = el('blockquote', 'wf-talk-line wf-talk-line--' + line.kind);
      quote.appendChild(el('q', '', line.text));
      const meta = [line.date, line.place, LABELS[line.kind] || ''].filter(Boolean);
      if (line.count > 1) meta.push('said ' + line.count + ' times');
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
