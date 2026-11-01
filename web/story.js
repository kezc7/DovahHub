/* Your Story reads evidence and deterministic narrative from native. It never invents events. */
(function () {
  'use strict';
  const byId = function (id) { return document.getElementById('story-' + id); };
  const route = document.querySelector('[data-route-panel="story"]');
  const content = byId('content');
  const labels = { overview: 'Overview', chapters: 'Chapters', timeline: 'Timeline', people: 'People', places: 'Places' };
  const kinds = { begin: 'The record begins', 'quest-start': 'Quest begun', 'quest-complete': 'Quest completed', 'quest-fail': 'Quest reported failed',
    'quest-stop': 'Quest stopped', 'quest-stage': 'Journal progress', level: 'Level milestone', skill: 'Skill milestone', discovery: 'Discovery', soul: 'Dragon souls', dragon: 'Dragon killed', 'named-death': 'Named death',
    marriage: 'Marriage', adoption: 'Family', home: 'Home', companion: 'Companion', milestone: 'Milestone', travel: 'Travels' };
  let view = 'overview', page = 0, chapter = 0, entity = '', search = '', category = 0;
  let generation = 0, epoch = null, pending = false, state = null;
  function active() { return !route.hidden && moduleOn('story'); }
  function el(tag, className, text) {
    const node = document.createElement(tag); if (className) node.className = className;
    if (text !== undefined) node.textContent = String(text); return node;
  }
  function say(text) { byId('status').textContent = text || ''; }
  function controls() {
    const available = !!state && state.available;
    byId('refresh').disabled = pending;
    ['enabled', 'perspective', 'detail', 'dates', 'photos', 'export-json', 'export-markdown'].forEach(function (key) {
      byId(key).disabled = pending || !available;
    });
    byId('prev').disabled = pending || page === 0;
    byId('next').disabled = pending || !state || page + 1 >= state.pages;
    byId('chapter-prev').disabled = pending || chapter <= 1;
    byId('chapter-next').disabled = pending || !state || chapter >= state.chapterList.length;
    byId('chapter').disabled = pending || !state || !state.chapterList.length;
  }
  function request(action) {
    if (!active() || pending) return;
    const method = action ? 'dovahhubStoryAction' : 'dovahhubGetStory';
    if (typeof window[method] !== 'function') { pending = false; say('Your Story is available in Skyrim.'); controls(); return; }
    generation++; pending = true; controls(); say(action ? 'Applying your request…' : 'Turning the pages…');
    window[method](JSON.stringify(Object.assign({ generation: generation, epoch: epoch, view: view, page: page, chapter: chapter,
      entity: entity, search: search, category: category }, action || {})));
  }
  function fact(list, name, value) { const row = el('div'); row.append(el('dt', '', name), el('dd', '', value || '—')); list.appendChild(row); }
  function entry(row) {
    const item = el('article', 'wf-story-entry'); item.tabIndex = 0; item.dataset.meridianId = 'story-event-' + row.id;
    // Scrapbook picture for this moment, if there is one.
    if (typeof row.photo === 'string' && /^story-photos\/[0-9a-f]{16}-[0-9]+\.jpg$/.test(row.photo)) {
      item.classList.add('has-photo');
      const figure = el('figure', 'wf-story-photo');
      const picture = document.createElement('img');
      picture.src = row.photo; picture.alt = ''; picture.decoding = 'async';
      picture.addEventListener('error', function () { figure.remove(); item.classList.remove('has-photo'); });
      const remove = button('Remove picture', function (event) { event.stopPropagation(); request({ op: 'remove-photo', id: row.id }); });
      remove.classList.add('wf-story-photo-remove');
      figure.append(picture, remove);
      item.appendChild(figure);
    }
    const when = state.options.dates ? (row.dateEnd && row.dateEnd !== row.date ? row.date + ' – ' + row.dateEnd : row.date) : '';
    // Another mod's moment is labelled with that mod's tab.
    const kind = row.kind === 'module' ? ((window.dovahhubModuleTitle && window.dovahhubModuleTitle(row.module)) || 'Another mod') : kinds[row.kind];
    item.appendChild(el('small', '', [when, kind || 'Observed event', row.location].filter(Boolean).join(' · ')));
    item.appendChild(el('p', '', row.text || row.subject || 'Recorded event'));
    // A line someone in the quest said to the player.
    if (row.quote && typeof row.quote.text === 'string' && row.quote.text) {
      const quote = el('blockquote', 'wf-story-quote');
      quote.append(el('p', '', '“' + row.quote.text + '”'), el('cite', '', '— ' + (row.quote.speaker || 'Someone') + (state.options.dates && row.quote.date ? ', ' + row.quote.date : '')));
      item.appendChild(quote);
    }
    return item;
  }
  function button(text, onClick) {
    const node = el('button', 'hearth-proof-button', text); node.type = 'button'; node.addEventListener('click', onClick); return node;
  }
  function render() {
    if (!active()) return;
    const focus = document.activeElement && document.activeElement.dataset.meridianId;
    content.replaceChildren();
    const available = !!state && state.available;
    byId('title').textContent = view === 'overview' ? 'Your Story' : labels[view];
    byId('kicker').textContent = available ? (state.options.enabled ? 'A life in the making' : 'Recording paused · your history is kept') : 'A living biography';
    byId('search-form').hidden = !['timeline', 'people', 'places'].includes(view);
    byId('category').hidden = view !== 'timeline';
    byId('chapter-tools').hidden = view !== 'chapters';
    byId('pagination').hidden = !available || view === 'overview' || state.pages <= 1;
    document.querySelectorAll('[data-story-view]').forEach(function (node) {
      const selected = node.dataset.storyView === view; node.classList.toggle('is-selected', selected); node.setAttribute('aria-pressed', String(selected));
    });
    if (!available) content.appendChild(el('p', '', 'Load a save in Skyrim to read this character’s story.'));
    else if (view === 'overview') { cover();
    } else if (view === 'chapters' || view === 'timeline') {
      if (view === 'chapters') {
        byId('chapter').replaceChildren();
        state.chapterList.forEach(function (row) { const option = el('option', '', 'Chapter ' + row.id + ' — ' + row.title); option.value = row.id; byId('chapter').appendChild(option); });
        byId('chapter').value = String(chapter);
        const selected = state.chapterList.find(function (row) { return row.id === chapter; });
        if (selected) content.appendChild(el('h3', '', selected.title));
      }
      if (!state.rows.length) content.appendChild(el('p', '', state.totalEvents ? 'No records match this view.' : 'Your book is waiting for its first recorded event.'));
      state.rows.forEach(function (row) { content.appendChild(entry(row)); });
    } else {
      content.appendChild(el('p', '', view === 'people' ? 'Characters with supported recorded events. Proximity and ordinary dialogue do not establish a relationship.' : 'Discoveries and locations where events were recorded. Names without marker identities are kept separate.'));
      if (!state.rows.length) content.appendChild(el('p', '', 'No supported records in this view yet.'));
      state.rows.forEach(function (row) {
        const item = button(row.name + ' · ' + row.count + ' recorded event' + (row.count === 1 ? '' : 's'), function () { entity = row.key; request(); });
        item.classList.add('wf-story-entry'); item.classList.toggle('is-selected', row.key === entity); item.setAttribute('aria-pressed', String(row.key === entity));
        item.dataset.meridianId = 'story-entity-' + row.key;
        content.appendChild(item);
        if (row.key === entity) {
          const facts = el('dl', 'hearth-facts'); fact(facts, 'Evidence', row.context);
          if (view === 'people') { fact(facts, 'Recorded race', row.race); fact(facts, 'Recorded faction', row.affiliation); fact(facts, 'Relationship', 'Not recorded'); }
          else fact(facts, 'Region metadata', row.region);
          if (state.options.dates) fact(facts, 'First recorded event', row.firstDate);
          content.appendChild(facts); state.related.forEach(function (event) { content.appendChild(entry(event)); });
        }
      });
    }
    if (state) { byId('page').textContent = 'Page ' + (page + 1) + ' of ' + state.pages; }
    controls();
    if (focus) {
      const replacement = Array.from(content.querySelectorAll('[data-meridian-id]')).find(function (node) { return node.dataset.meridianId === focus; });
      moveHighlight(replacement || document.querySelector('[data-story-view="' + view + '"]'));
    }
  }
  // Cover: who you are, the newest picture, the current chapter and the contents.
  function cover() {
    const c = state.character || {};
    const sheet = el('div', 'wf-story-cover');
    const art = el('figure', 'wf-story-cover-art');
    const photo = state.coverPhoto;
    if (photo && typeof photo.photo === 'string' && /^story-photos\/[0-9a-f]{16}-[0-9]+\.jpg$/.test(photo.photo)) {
      const picture = document.createElement('img');
      picture.src = photo.photo; picture.alt = ''; picture.decoding = 'async';
      picture.addEventListener('error', function () { picture.remove(); art.classList.add('is-empty'); });
      art.appendChild(picture);
      if (photo.entry && typeof photo.entry.text === 'string') art.appendChild(el('figcaption', '', photo.entry.text));
    } else {
      art.classList.add('is-empty');
    }
    const text = el('div', 'wf-story-cover-text');
    const head = el('div', 'wf-story-cover-head');
    const face = document.createElement('img');
    face.className = 'wf-story-cover-face'; face.alt = ''; face.src = 'portraits/card-player.png';
    face.addEventListener('error', function () { face.remove(); });
    const names = el('div');
    names.append(el('div', 'hearth-detail-kicker', 'The story of'), el('h3', 'wf-story-cover-name', c.name || 'Your character'));
    head.append(face, names);
    text.appendChild(head);
    text.appendChild(el('p', 'wf-story-cover-line', [c.race, c.level ? 'Level ' + c.level : '', c.day ? 'Day ' + c.day : ''].filter(Boolean).join(' · ')));
    const totals = c.totals || {};
    const tally = [[totals.quests, 'quest', 'quests'], [totals.dragons, 'dragon', 'dragons'], [totals.places, 'place', 'places']]
      .filter(function (t) { return Number.isInteger(t[0]); }).map(function (t) { return t[0].toLocaleString('en-US') + ' ' + (t[0] === 1 ? t[1] : t[2]); });
    if (tally.length) text.appendChild(el('p', 'wf-story-cover-tally', tally.join(' · ')));
    const chapters = state.chapterList;
    if (!state.totalEvents) {
      text.appendChild(el('p', '', state.options.enabled ? 'Your story begins with your next adventure. Earlier adventures will not be reconstructed or invented.' : 'Recording is off. Earlier adventures will not be reconstructed or invented.'));
      if (!state.options.enabled) text.appendChild(button('Begin recording', function () { const options = readOptions(); options.enabled = true; request({ op: 'options', options: options }); }));
    } else if (chapters.length) {
      const now = chapters[chapters.length - 1];
      const box = el('div', 'wf-story-now');
      box.append(el('div', 'hearth-detail-kicker', 'Now · Chapter ' + now.id), el('b', '', now.title), el('small', '', now.count + ' moment' + (now.count === 1 ? '' : 's')));
      text.appendChild(box);
      text.appendChild(button('Continue reading', function () { view = 'chapters'; chapter = 0; page = 0; request(); }));
    }
    sheet.append(art, text);
    content.appendChild(sheet);
    if (chapters.length > 1) {
      content.appendChild(el('h3', '', 'Contents'));
      const list = el('ol', 'wf-story-contents');
      chapters.slice(-12).forEach(function (row) {
        const item = el('li');
        const open = button('', function () { view = 'chapters'; chapter = row.id; page = 0; request(); });
        open.dataset.meridianId = 'story-contents-' + row.id;
        open.append(el('span', 'wf-story-contents-num', String(row.id)), el('span', 'wf-story-contents-title', row.title), el('small', '', state.options.dates ? row.date : ''));
        item.appendChild(open);
        list.appendChild(item);
      });
      content.appendChild(list);
      if (chapters.length > 12) content.appendChild(el('small', '', 'The latest 12 of ' + chapters.length + ' chapters. Chapters has them all.'));
    }
    if (state.latest.length) { content.appendChild(el('h3', '', 'Latest records')); state.latest.forEach(function (row) { content.appendChild(entry(row)); }); }
    if (Array.isArray(c.factions) && c.factions.length) {
      content.appendChild(el('h3', '', 'Current named affiliations'));
      content.appendChild(el('p', '', c.factions.join(' · ')));
      content.appendChild(el('small', '', 'Current memberships only; joining dates and leadership are not inferred.' + (c.factionsLimited ? ' Showing the first 64 named affiliations.' : '')));
    }
  }
  // The remaining options; the rest keep their defaults.
  function readOptions() {
    return { enabled: byId('enabled').checked, detailed: byId('detail').checked, notifications: false,
      chapters: true, dates: byId('dates').checked, perspective: byId('perspective').value, categories: 15 };
  }
  window.dovahhubSetStory = function (data) {
    if (!active() || !data || data.generation !== generation || !Number.isSafeInteger(data.epoch)) return;
    const switched = epoch !== null && epoch !== data.epoch; epoch = data.epoch; pending = false;
    if (switched) { state = null; view = 'overview'; page = chapter = 0; entity = search = ''; category = 0; byId('search').value = ''; byId('category').value = '0'; request(); return; }
    state = Object.assign({ character: {}, options: {}, rows: [], latest: [], related: [], chapterList: [], counts: {}, pages: 1, totalEvents: 0 }, data);
    ['rows', 'latest', 'related', 'chapterList'].forEach(function (key) { if (!Array.isArray(state[key])) state[key] = []; });
    page = Number.isSafeInteger(state.page) ? state.page : 0; chapter = Number.isSafeInteger(state.chapter) ? state.chapter : 0;
    const options = state.options;
    byId('enabled').checked = options.enabled === true; byId('perspective').value = options.perspective || 'first'; byId('detail').checked = options.detailed === true;
    byId('dates').checked = options.dates === true;
    byId('photos').checked = state.photos !== false;
    render();
    say(data.message || (data.dropped || data.queueDropped ? 'Some events were not retained because a recording limit was reached. Export your record before a long continuation.' : 'Only events observed while recording is enabled appear here.'));
  };
  window.dovahhubStoryEnter = function () { if (active()) request(); };
  window.dovahhubStoryResume = function () { if (active()) request(); };
  window.dovahhubStoryClosed = function () { generation++; pending = false; state = null; content.replaceChildren(); byId('chapter').replaceChildren(); controls(); };
  document.querySelectorAll('[data-story-view]').forEach(function (node) {
    node.addEventListener('click', function () { if (pending) return; view = node.dataset.storyView; page = chapter = 0; entity = search = ''; byId('search').value = ''; request(); });
  });
  byId('refresh').addEventListener('click', function () { request(); });
  byId('photos').addEventListener('change', function () { request({ op: 'photos', on: byId('photos').checked }); });
  ['enabled', 'perspective', 'detail', 'dates'].forEach(function (key) {
    byId(key).addEventListener('change', function () { request({ op: 'options', options: readOptions() }); });
  });
  byId('search-form').addEventListener('submit', function (event) { event.preventDefault(); if (pending) return; search = byId('search').value; category = Number(byId('category').value); page = 0; request(); });
  byId('category').addEventListener('change', function () { category = Number(byId('category').value); page = 0; request(); });
  byId('chapter').addEventListener('change', function () { chapter = Number(byId('chapter').value); page = 0; request(); });
  byId('chapter-prev').addEventListener('click', function () { chapter--; page = 0; request(); });
  byId('chapter-next').addEventListener('click', function () { chapter++; page = 0; request(); });
  byId('prev').addEventListener('click', function () { if (page > 0) { page--; request(); } });
  byId('next').addEventListener('click', function () { page++; request(); });
  ['json', 'markdown'].forEach(function (format) { byId('export-' + format).addEventListener('click', function () { request({ op: 'export', format: format }); }); });
  controls();
})();
