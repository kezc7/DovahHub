/* Your Story reads evidence and deterministic narrative from native. It never invents events. */
(function () {
  'use strict';
  const byId = function (id) { return document.getElementById('story-' + id); };
  const route = document.querySelector('[data-route-panel="story"]');
  const content = byId('content');
  const labels = { overview: DovahHubI18n.message("s_0efc2e6be4c2"), chapters: DovahHubI18n.message("s_034e27330489"), timeline: DovahHubI18n.message("s_018514a3d58a"), people: DovahHubI18n.message("s_b37554f695b1"), places: DovahHubI18n.message("s_0cd3597453ab") };
  const P = DovahHubI18n.phrase, N = DovahHubI18n.native;
  const kinds = { begin: P('The record begins'), 'quest-start': P('Quest begun'), 'quest-complete': P('Quest completed'), 'quest-fail': P('Quest reported failed'),
    'quest-stop': P('Quest stopped'), 'quest-stage': P('Journal progress'), level: P('Level milestone'), skill: P('Skill milestone'), discovery: P('Discovery'), soul: P('Dragon souls'), dragon: P('Dragon killed'), 'named-death': P('Named death'),
    marriage: P('Marriage'), adoption: P('Family'), home: P('Home'), companion: P('Companion'), milestone: P('Milestone'), travel: P('Travels') };
  let view = 'overview', page = 0, chapter = 0, entity = '', search = '', category = 0;
  let generation = 0, epoch = null, pending = false, state = null;
  function active() { return !route.hidden && moduleOn('story'); }
  function el(tag, className, text) {
    const node = document.createElement(tag); if (className) node.className = className;
    if (text !== undefined) DovahHubI18n.setText(node, text); return node;
  }
  function say(text) { DovahHubI18n.setText(byId('status'), ((text || ''))); }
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
    if (typeof window[method] !== 'function') { pending = false; say(DovahHubI18n.message("s_0ca542a8fb92")); controls(); return; }
    generation++; pending = true; controls(); say(action ? DovahHubI18n.message("s_0317cb24ba8f") : DovahHubI18n.message("s_f06f0325c959"));
    window[method](JSON.stringify(Object.assign({ generation: generation, epoch: epoch, view: view, page: page, chapter: chapter,
      entity: entity, search: search, category: category }, action || {})));
  }
  function fact(list, name, value) { const row = el('div'); row.append(el('dt', '', name), el('dd', '', (value || '—'))); list.appendChild(row); }
  function entry(row) {
    const item = el('article', 'wf-story-entry'); item.tabIndex = 0; item.dataset.meridianId = 'story-event-' + row.id;
    // Scrapbook picture for this moment, if there is one.
    if (typeof row.photo === 'string' && /^story-photos\/[0-9a-f]{16}-[0-9]+(-[0-9a-f]{8})?\.jpg$/.test(row.photo)) {
      item.classList.add('has-photo');
      const figure = el('figure', 'wf-story-photo');
      const picture = document.createElement('img');
      picture.alt = ''; picture.decoding = 'async';
      const gone = function () { figure.remove(); item.classList.remove('has-photo'); };
      picture.addEventListener('error', gone);
      const remove = button(DovahHubI18n.message("s_2ebb22b3bc95"), function (event) { event.stopPropagation(); request({ op: 'remove-photo', id: row.id }); });
      remove.classList.add('wf-story-photo-remove');
      figure.append(picture, remove);
      item.appendChild(figure);
      // DHUB-239: the photos are in SKSE/Plugins/DovahHub/pictures; native sends each one.
      if (window.DovahHubPictures) window.DovahHubPictures.show(picture, row.photo, gone); else gone();
    }
    const when = state.options.dates ? (row.dateEnd && row.dateEnd !== row.date ? DovahHubI18n.join([N(row.date), ' – ', N(row.dateEnd)]) : N(row.date)) : '';
    // Another mod's moment is labelled with that mod's tab.
    const kind = row.kind === 'module' ? (row.module === 'ledger' ? P('Ledger') : (window.dovahhubModuleTitle && window.dovahhubModuleTitle(row.module)) || P('Another mod')) : kinds[row.kind];  // DHUB-105: the Ledger's own moments
    item.appendChild(el('small', '', dotted([when, kind || P('Observed event'), row.location])));
    item.appendChild(el('p', '', (N(row.text) || row.subject || DovahHubI18n.message("s_c66fcdaa1e54"))));
    // A line someone in the quest said to the player.
    if (row.quote && typeof row.quote.text === 'string' && row.quote.text) {
      const quote = el('blockquote', 'wf-story-quote');
      quote.append(el('p', '', '“' + row.quote.text + '”'), el('cite', '', DovahHubI18n.join(['— ', row.quote.speaker || P('Someone'), state.options.dates && row.quote.date ? ', ' : '', state.options.dates && row.quote.date ? N(row.quote.date) : ''])));
      item.appendChild(quote);
    }
    return item;
  }
  // Parts joined with " · ", each translated where it is interface text.
  function dotted(parts) {
    const kept = parts.filter(function (part) { return part && String(part); });
    const joined = [];
    kept.forEach(function (part, i) { if (i) joined.push(' · '); joined.push(part); });
    return DovahHubI18n.join(joined);
  }
  function button(text, onClick) {
    const node = el('button', 'hearth-proof-button', text); node.type = 'button'; node.addEventListener('click', onClick); return node;
  }
  function render() {
    if (!active()) return;
    const focus = document.activeElement && document.activeElement.dataset.meridianId;
    content.replaceChildren();
    const available = !!state && state.available;
    DovahHubI18n.setText(byId('title'), (view === 'overview' ? DovahHubI18n.message("s_b10528f5a3ba") : labels[view]));
    DovahHubI18n.setText(byId('kicker'), (available ? (state.options.enabled ? DovahHubI18n.message("s_ee7caa479bc0") : DovahHubI18n.message("s_ef29e0e29579")) : DovahHubI18n.message("s_b45c74b5eec5")));
    byId('search-form').hidden = !['timeline', 'people', 'places'].includes(view);
    byId('category').hidden = view !== 'timeline';
    byId('chapter-tools').hidden = view !== 'chapters';
    byId('pagination').hidden = !available || view === 'overview' || state.pages <= 1;
    document.querySelectorAll('[data-story-view]').forEach(function (node) {
      const selected = node.dataset.storyView === view; node.classList.toggle('is-selected', selected); node.setAttribute('aria-pressed', String(selected));
    });
    if (!available) content.appendChild(el('p', '', DovahHubI18n.message("s_39e4a2745383")));
    else if (view === 'overview') { cover();
    } else if (view === 'chapters' || view === 'timeline') {
      if (view === 'chapters') {
        byId('chapter').replaceChildren();
        state.chapterList.forEach(function (row) { const option = el('option', '', DovahHubI18n.message("s_b3d105a5b52e", [row.id, N(row.title)])); option.value = row.id; byId('chapter').appendChild(option); });
        byId('chapter').value = String(chapter);
        const selected = state.chapterList.find(function (row) { return row.id === chapter; });
        if (selected) content.appendChild(el('h3', '', N(selected.title)));
      }
      if (!state.rows.length) content.appendChild(el('p', '', state.totalEvents ? DovahHubI18n.message("s_119b2132c05d") : DovahHubI18n.message("s_fc90f4a876be")));
      state.rows.forEach(function (row) { content.appendChild(entry(row)); });
    } else {
      content.appendChild(el('p', '', view === 'people' ? DovahHubI18n.message("s_c8b58314c17f") : DovahHubI18n.message("s_d6b386dab6e7")));
      if (!state.rows.length) content.appendChild(el('p', '', DovahHubI18n.message("s_9ef11f57f1ce")));
      state.rows.forEach(function (row) {
        const item = button(DovahHubI18n.message("s_5ffd8ab22340", [row.name, row.count, row.count === 1 ? '' : DovahHubI18n.message("s_a0f1490a20d0")]), function () { entity = row.key; request(); });
        item.classList.add('wf-story-entry'); item.classList.toggle('is-selected', row.key === entity); item.setAttribute('aria-pressed', String(row.key === entity));
        item.dataset.meridianId = 'story-entity-' + row.key;
        content.appendChild(item);
        if (row.key === entity) {
          const facts = el('dl', 'hearth-facts'); fact(facts, DovahHubI18n.message("s_7ea014de7bfb"), N(row.context));
          if (view === 'people') { fact(facts, DovahHubI18n.message("s_78ad0808cfb2"), row.race); fact(facts, DovahHubI18n.message("s_b36e8224809a"), row.affiliation); fact(facts, DovahHubI18n.message("s_9b4a86cba424"), DovahHubI18n.message("s_305cc3649e63")); }
          else fact(facts, DovahHubI18n.message("s_cc79c95cc45f"), row.region);
          if (state.options.dates) fact(facts, DovahHubI18n.message("s_d22f6f5cf263"), N(row.firstDate));
          content.appendChild(facts); state.related.forEach(function (event) { content.appendChild(entry(event)); });
        }
      });
    }
    if (state) { DovahHubI18n.setText(byId('page'), DovahHubI18n.message("s_c10e74900e3b", [page + 1, state.pages])); }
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
    if (photo && typeof photo.photo === 'string' && /^story-photos\/[0-9a-f]{16}-[0-9]+(-[0-9a-f]{8})?\.jpg$/.test(photo.photo)) {
      const picture = document.createElement('img');
      picture.alt = ''; picture.decoding = 'async';
      const gone = function () { picture.remove(); art.classList.add('is-empty'); };
      picture.addEventListener('error', gone);
      art.appendChild(picture);
      if (window.DovahHubPictures) window.DovahHubPictures.show(picture, photo.photo, gone); else gone();
      if (photo.entry && typeof photo.entry.text === 'string') art.appendChild(el('figcaption', '', N(photo.entry.text)));
    } else {
      art.classList.add('is-empty');
    }
    const text = el('div', 'wf-story-cover-text');
    const head = el('div', 'wf-story-cover-head');
    // This playthrough's card picture only (native names it per playthrough); none until one is made.
    const face = document.createElement('img');
    face.className = 'wf-story-cover-face'; face.alt = '';
    face.addEventListener('error', function () { face.remove(); });
    const wanted = typeof state.cardPicture === 'string' && /^portraits\/card-[0-9a-f]{16}\.png$/.test(state.cardPicture) && window.DovahHubPictures;
    const names = el('div');
    names.append(el('div', 'hearth-detail-kicker', DovahHubI18n.message("s_888994356d2f")), el('h3', 'wf-story-cover-name', (c.name || DovahHubI18n.message("s_ba1c4c9750b8"))));
    head.append(face, names);
    // DHUB-239: the card picture is in SKSE/Plugins/DovahHub/pictures; native sends it, saved again or not.
    if (wanted) window.DovahHubPictures.show(face, state.cardPicture, function () { face.remove(); }, true);
    text.appendChild(head);
    text.appendChild(el('p', 'wf-story-cover-line', dotted([c.race, c.level ? P('Level {0}', [c.level]) : '', c.day ? P('Day {0}', [c.day]) : ''])));
    const totals = c.totals || {};
    const count = function (n, one, many) { return Number.isInteger(n) ? (n === 1 ? one : many) : ''; };
    const n = function (value) { return Number.isInteger(value) ? value.toLocaleString('en-US') : ''; };
    const tally = [count(totals.quests, P('{0} quest', [n(totals.quests)]), P('{0} quests', [n(totals.quests)])),
      count(totals.dragons, P('{0} dragon', [n(totals.dragons)]), P('{0} dragons', [n(totals.dragons)])),
      count(totals.places, P('{0} place', [n(totals.places)]), P('{0} places', [n(totals.places)]))].filter(Boolean);
    if (tally.length) text.appendChild(el('p', 'wf-story-cover-tally', dotted(tally)));
    const chapters = state.chapterList;
    if (!state.totalEvents) {
      text.appendChild(el('p', '', state.options.enabled ? DovahHubI18n.message("s_b074fda163b6") : DovahHubI18n.message("s_12bdf80d0198")));
      if (!state.options.enabled) text.appendChild(button(DovahHubI18n.message("s_93cd2212e019"), function () { const options = readOptions(); options.enabled = true; request({ op: 'options', options: options }); }));
    } else if (chapters.length) {
      const now = chapters[chapters.length - 1];
      const box = el('div', 'wf-story-now');
      box.append(el('div', 'hearth-detail-kicker', DovahHubI18n.message("s_0c6258805ca1", [now.id])), el('b', '', N(now.title)), el('small', '', DovahHubI18n.message("s_9ebf2a1564ed", [now.count, now.count === 1 ? '' : DovahHubI18n.message("s_a0f1490a20d0")])));
      text.appendChild(box);
      text.appendChild(button(DovahHubI18n.message("s_4f4840a82399"), function () { view = 'chapters'; chapter = 0; page = 0; request(); }));
    }
    sheet.append(art, text);
    content.appendChild(sheet);
    if (chapters.length > 1) {
      content.appendChild(el('h3', '', DovahHubI18n.message("s_f5cbdf6bfb51")));
      const list = el('ol', 'wf-story-contents');
      chapters.slice(-12).forEach(function (row) {
        const item = el('li');
        const open = button('', function () { view = 'chapters'; chapter = row.id; page = 0; request(); });
        open.dataset.meridianId = 'story-contents-' + row.id;
        open.append(el('span', 'wf-story-contents-num', String(row.id)), el('span', 'wf-story-contents-title', N(row.title)), el('small', '', state.options.dates ? N(row.date) : ''));
        item.appendChild(open);
        list.appendChild(item);
      });
      content.appendChild(list);
      if (chapters.length > 12) content.appendChild(el('small', '', DovahHubI18n.message("s_9935dbeb83da", [chapters.length])));
    }
    if (state.latest.length) { content.appendChild(el('h3', '', DovahHubI18n.message("s_b697f51f31d0"))); state.latest.forEach(function (row) { content.appendChild(entry(row)); }); }
    if (Array.isArray(c.factions) && c.factions.length) {
      content.appendChild(el('h3', '', DovahHubI18n.message("s_b449064b8cbe")));
      content.appendChild(el('p', '', c.factions.join(' · ')));
      content.appendChild(el('small', '', DovahHubI18n.message("s_f22bfb11d143", [c.factionsLimited ? DovahHubI18n.message("s_7ae5be731152") : ''])));
    }
  }
  // The remaining options; the rest keep their defaults.
  function readOptions() {
    return { enabled: byId('enabled').checked, detailed: byId('detail').checked, notifications: false,
      chapters: true, dates: byId('dates').checked, perspective: byId('perspective').value, categories: 15 };
  }
  // Markdown export: native sends the whole story and how each line was built; it is written here in the
  // page's language and sent back to be saved, once the reply to the "book" request has come.
  let exportText = '';
  // As native escapes it: line breaks become spaces, Markdown's marks are escaped.
  function markdownText(value) { return String(value == null ? '' : value).replace(/[\r\n]/g, ' ').replace(/([\\`*_{}[\]<>#!|])/g, '\\$1'); }
  window.dovahhubStoryBook = function (book) {
    if (!book || !Array.isArray(book.chapters)) return;
    DovahHubI18n.learn(book.learn);
    const lines = ['# ' + String(P('Your Story')) + ' — ' + markdownText(book.name), '', String(P('A record of observed events, not a reconstruction of unrecorded adventures.')), ''];
    book.chapters.forEach(function (chapter) {
      lines.push('## ' + String(P('Chapter {0} — {1}', [chapter.id, markdownText(N(chapter.title))])), '');
      (Array.isArray(chapter.entries) ? chapter.entries : []).forEach(function (row) {
        const date = book.dates && row.date ? '*' + markdownText(N(row.date)) + '* — ' : '';
        lines.push(date + markdownText(N(row.text)), '');
      });
    });
    if (book.dropped) lines.push(String(P('Recording reached its storage limit; some later events were not retained.')));
    exportText = lines.join('\n') + '\n';
  };
  window.dovahhubSetStory = function (data) {
    if (!active() || !data || data.generation !== generation || !Number.isSafeInteger(data.epoch)) return;
    const switched = epoch !== null && epoch !== data.epoch; epoch = data.epoch; pending = false;
    if (switched) { exportText = ''; state = null; view = 'overview'; page = chapter = 0; entity = search = ''; category = 0; byId('search').value = ''; byId('category').value = '0'; request(); return; }
    state = Object.assign({ character: {}, options: {}, rows: [], latest: [], related: [], chapterList: [], counts: {}, pages: 1, totalEvents: 0 }, data);
    ['rows', 'latest', 'related', 'chapterList'].forEach(function (key) { if (!Array.isArray(state[key])) state[key] = []; });
    page = Number.isSafeInteger(state.page) ? state.page : 0; chapter = Number.isSafeInteger(state.chapter) ? state.chapter : 0;
    const options = state.options;
    byId('enabled').checked = options.enabled === true; byId('perspective').value = options.perspective || 'first'; byId('detail').checked = options.detailed === true;
    byId('dates').checked = options.dates === true;
    byId('photos').checked = state.photos !== false;
    render();
    say(N(data.message) || (data.dropped || data.queueDropped ? DovahHubI18n.message("s_f70a1600fb4f") : DovahHubI18n.message("s_5238d46faef1")));
    if (exportText) { const text = exportText; exportText = ''; request({ op: 'export', format: 'markdown', text: text }); }
  };
  window.dovahhubStoryEnter = function () { if (active()) request(); };
  window.dovahhubStoryResume = function () { if (active()) request(); };
  window.dovahhubStoryClosed = function () { generation++; pending = false; state = null; exportText = ''; content.replaceChildren(); byId('chapter').replaceChildren(); controls(); };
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
  byId('export-json').addEventListener('click', function () { request({ op: 'export', format: 'json' }); });
  byId('export-markdown').addEventListener('click', function () { exportText = ''; request({ op: 'book' }); });
  controls();
})();
