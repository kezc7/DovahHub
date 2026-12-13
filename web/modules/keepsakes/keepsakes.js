// DovahHub Keepsakes: the tab (DKS-2). Three pages, one per feature: trophies, wanted posters and letters. The DLL
// keeps everything and words it in the shown language; this page asks for it ("state") and lays it out: a list of
// rows per page, and the selected row's card (its lines and, for a poster kept, its picture). Every word of the page's
// own goes through t() and the catalogue (tools/localization/catalog.txt).
(function (root) {
  'use strict';

  let language = 'en';
  function t(key) {
    const table = language !== 'en' && root.DovahKeepsakesLocales ? root.DovahKeepsakesLocales[language] : null;
    // English is the key, less any context after '#' (src/core/Localization.h)
    return (table && table[key]) || String(key).split('#')[0];
  }
  function setLanguage(code) { language = code || 'en'; }

  const PAGES = ['trophies', 'posters', 'letters', 'walls'];

  // the rows and the card, as plain data the tests can check: [{id, title, meta, lines, picture}]
  function rowsFor(state, page) {
    const items = (state && state[page] && state[page].items) || [];
    return items.filter(function (item) { return item && typeof item.id === 'string' && typeof item.title === 'string'; });
  }

  // What the page holds of one save: its rows (state) and the selected row of each page. Another save loading or a new
  // game forgets both (SAVE-LEAK), and a reply asked for before that is dropped when it comes (its generation is old).
  function newView() { return { state: null, selected: {}, generation: 0, box: 'all', open: {}, showHidden: false }; }
  function forgetSave(view) {
    view.state = null;
    for (const page of Object.keys(view.selected)) delete view.selected[page];
    view.open = {};
    view.showHidden = false;
    view.generation += 1;
  }

  // DKS-38: no native <select> on the page (players use a controller). Each choice in the markup is a
  // <button data-choice> that DovahHub's list opens: DovahHubChoices.upgrade (DovahHub 0.99.12) gives it a select's
  // value, options, replaceChildren and change event, so the letter form's code reads it as it read a select. A
  // DovahHub before 0.99.12 has no list to open, and there a plain <select> takes the button's place so the form still
  // works. Returns 'list' or 'select'.
  function useChoiceLists(scope, choices, doc) {
    const upgrade = choices && typeof choices.upgrade === 'function' ? choices.upgrade : null;
    for (const button of Array.from(scope.querySelectorAll('button[data-choice]'))) {
      if (upgrade) { upgrade(button); continue; }
      const select = doc.createElement('select');
      select.className = button.className;
      for (const name of button.getAttributeNames()) if (name.indexOf('data-dks') === 0) select.setAttribute(name, button.getAttribute(name));
      button.replaceWith(select);
    }
    return upgrade ? 'list' : 'select';
  }

  // DKS-50: what a reply says when its request couldn't be done: the DLL's own words ("error", in the shown language),
  // or one of its few codes ("message"); "" when it was done
  const NOT_HOME = {
    trophyMount: 'Trophies are hung in a home you own. Go home first.',
    posterHang: 'Kept posters are hung in a home you own. Go home first.',
    frameHang: 'Portraits and charters are hung in a home you own. Go home first.',
    writingBoxPlace: 'A writing box is set down in a home you own. Go home first.',
  };
  function replyWords(request, reply) {
    if (!reply || typeof reply !== 'object') return t("I couldn't reach DovahHub Keepsakes. Is it installed and loaded?");
    if (typeof reply.error === 'string' && reply.error) return reply.error;
    if (request === 'portraitOrder' && reply.queued) return t('Waiting');
    if (reply.message === 'home' && NOT_HOME[request]) return t(NOT_HOME[request]);
    if (reply.message === 'busy') return t('Something else is being placed. Finish that first.');
    if (reply.message === 'off') return t('Letters are turned off in Settings.');
    return '';
  }

  // DKS-50: a danger action asks first (DovahHub's MODULE-STYLE.md). DovahHub's own question box from 0.95.1
  // (mod.confirm), opening on the safe button; before that, a second press of the same button. Resolves true to go on.
  function askFirst(action, confirm, pressedBefore) {
    if (!action || !action.danger) return Promise.resolve(true);
    if (typeof confirm !== 'function') return Promise.resolve(!!pressedBefore);
    const words = action.confirm || {};
    return Promise.resolve(confirm({ text: words.text || t('Are you sure?'), yes: words.yes || action.label, no: words.no || t('Keep it'), danger: true }))
      .then(function (yes) { return yes === true; }, function () { return false; });
  }

  // DKS-55: letters by person. A group a person (the DLL's threads, in the order of their names), holding the person's
  // letters the chosen box shows ('inbox', 'waiting', 'sent' or 'all'); a person with none in that box is left out. The
  // group's own line counts all their letters, whatever the box.
  const BOXES = ['inbox', 'waiting', 'sent', 'all'];
  function groupsFor(state, rows, box) {
    const threads = (state && state.letters && Array.isArray(state.letters.threads)) ? state.letters.threads : [];
    const shown = rows.filter(function (row) { return box === 'all' || row.box === box; });
    const groups = [];
    for (const thread of threads) {
      const mine = shown.filter(function (row) { return row.with === thread.id; });
      if (mine.length) groups.push({ thread: thread, rows: mine });
    }
    return groups;
  }
  function fill(key, values) {
    let text = t(key);
    values.forEach(function (value, i) { text = text.split('{' + i + '}').join(String(value)); });
    return text;
  }
  function threadMeta(thread) {
    const count = Number(thread.letters) || 0;
    const words = count === 1 ? t('1 letter') : fill('{0} letters', [count]);
    return Number(thread.unread) > 0 ? words + ' · ' + fill('{0} unread', [thread.unread]) : words;
  }

  // DKS-59: the Hall of Fame's rows: pinned ones first (the DLL's order), hidden ones only when asked for
  function hallRows(rows, showHidden) {
    return rows.filter(function (row) { return showHidden || !row.hidden; });
  }
  // DKS-59: an inscription's length as the DLL counts it: whole characters, not UTF-16 halves
  function characters(text) { return Array.from(String(text || '')).length; }

  // The pure parts, for tests/page
  root.DovahKeepsakesPage = { t, setLanguage, PAGES, rowsFor, newView, forgetSave, useChoiceLists, replyWords, askFirst, BOXES, groupsFor, threadMeta,
    hallRows, characters };

  if (typeof root.dovahhubModule !== 'function') return;
  const mod = root.dovahhubModule('keepsakes');
  const ui = mod.root.querySelector('[data-dks="root"]');
  if (!ui) return;
  useChoiceLists(ui, root.DovahHubChoices, document);

  // The suite's theme kit (dv- classes) is DovahHub's own, linked by its page (DHUB-217: the tab is built in, so there is
  // no older DovahHub to bring a copy for).

  let current = 'trophies';
  const view = newView();  // view.selected: page -> item id

  function panel(name) { return ui.querySelector('[data-dks-panel="' + name + '"]'); }
  const cards = {};
  for (const page of PAGES) cards[page] = panel(page).querySelector('[data-dks="card"]');

  function applyWords() {
    for (const el of ui.querySelectorAll('[data-i18n]')) el.textContent = t(el.getAttribute('data-i18n'));
  }

  function showPage(name) {
    if (PAGES.indexOf(name) < 0) return;
    current = name;
    if (name === 'walls') loadSitters();
    for (const chip of ui.querySelectorAll('[data-dks-page]')) chip.classList.toggle('is-active', chip.getAttribute('data-dks-page') === name);
    for (const page of PAGES) panel(page).hidden = page !== name;
  }

  function card(page, item) {
    const box = cards[page];
    box.textContent = '';
    box.hidden = !item;
    if (!item) return;
    const title = document.createElement('p');
    title.classList.add('dv-heading', 'dv-heading--small');
    title.textContent = item.title;
    box.appendChild(title);
    if (item.picture) {
      const img = document.createElement('img');
      img.className = 'dks__picture';
      img.alt = '';
      box.appendChild(img);
      if (/^modules\/keepsakes\/made\/[A-Za-z0-9._-]+$/.test(item.picture)) {
        // The old DovahHubKeepsakes.dll still keeps its posters in the page folder.
        img.src = item.picture;
      } else if (root.DovahHubPictures) {
        // DHUB-239: DovahHub's own are in SKSE/Plugins/DovahHub/pictures/keepsakes; native sends each one.
        root.DovahHubPictures.show(img, item.picture, function () { img.remove(); });
      } else {
        img.remove();
      }
    }
    for (const line of item.lines || []) {
      const p = document.createElement('p');
      p.className = 'dks__line';
      p.textContent = line;
      box.appendChild(p);
    }
    const actions = document.createElement('div');
    actions.className = 'dks__actions';
    // DKS-50: what the last action said back, when it couldn't be done
    const said = document.createElement('p');
    said.className = 'dks__note';
    said.hidden = true;
    function say(text) {
      said.textContent = text || '';
      said.hidden = !text;
    }
    // DKS-59: a trophy's inscription, the player's own words for the plaque
    if (page === 'trophies' && typeof item.inscription === 'string' && typeof item.trophy === 'number') inscription(box, item, say);
    // DKS-55: a received letter is answered from its card, the letter form open on its writer
    if (item.replyTo) {
      const reply = document.createElement('button');
      reply.type = 'button';
      reply.className = 'dv-button dv-button--primary';
      reply.textContent = t('Reply');
      reply.addEventListener('click', function () { openComposer(item.replyTo); });
      actions.appendChild(reply);
    }
    for (const action of item.actions || []) {
      const button = document.createElement('button');
      button.type = 'button';
      button.className = 'dv-button' + (action.danger ? ' dv-button--danger' : '');
      button.textContent = action.label;
      let pressed = false;  // without DovahHub's question box: armed by the first press
      button.addEventListener('click', function () {
        const confirm = typeof mod.confirm === 'function' ? mod.confirm.bind(mod) : null;
        if (action.danger && !confirm && !pressed) {
          pressed = true;
          say(t('Press again to confirm.'));
          return;
        }
        const asked = view.generation;
        askFirst(action, confirm, pressed).then(function (yes) {
          pressed = false;
          say('');
          if (!yes || asked !== view.generation) return;
          mod.call(action.request, action.payload || {}).then(function (reply) {
            if (asked !== view.generation) return;  // another save began loading meanwhile
            // a reply with words did nothing: it stays on the card (a refresh would draw the card again without it)
            const words = replyWords(action.request, reply);
            if (words) say(words);
            else refresh();
          });
        });
      });
      actions.appendChild(button);
    }
    if (actions.childNodes.length) {
      box.appendChild(actions);
      box.appendChild(said);
    }
  }

  function inscription(box, item, say) {
    const kicker = document.createElement('p');
    kicker.className = 'dv-kicker';
    kicker.textContent = t('Inscription');
    const field = document.createElement('input');
    field.type = 'text';
    field.className = 'dks__text dks__inscription';
    field.maxLength = 80;
    field.value = item.inscription;
    field.dataset.meridianId = 'dks-inscription-' + item.id;
    const count = document.createElement('p');
    count.className = 'dks__note dks__count';
    function counted() { count.textContent = fill('{0} / {1}', [characters(field.value), 80]); }
    field.addEventListener('input', counted);
    counted();
    const buttons = document.createElement('div');
    buttons.className = 'dks__actions';
    function send(text) {
      const asked = view.generation;
      mod.call('trophyInscribe', { id: item.trophy, text: text }).then(function (reply) {
        if (asked !== view.generation) return;
        const words = replyWords('trophyInscribe', reply);
        if (words) { say(words); return; }
        field.value = reply && typeof reply.text === 'string' ? reply.text : text;  // as the DLL kept it
        counted();
        say(t('Saved.'));
      });
    }
    for (const [label, primary, text] of [['Save', true, null], ['Clear', false, '']]) {
      const button = document.createElement('button');
      button.type = 'button';
      button.className = 'dv-button' + (primary ? ' dv-button--primary' : '');
      button.textContent = t(label);
      button.addEventListener('click', function () { send(text === null ? field.value : text); });
      buttons.appendChild(button);
    }
    box.appendChild(kicker);
    box.appendChild(field);
    box.appendChild(count);
    box.appendChild(buttons);
  }

  // one row of a page's list: its title, its meta on the right; a dot before an unread letter
  function listRow(page, item, extra) {
    const row = document.createElement('button');
    row.type = 'button';
    row.classList.add('dv-row', 'dks__row');
    if (extra) row.classList.add(extra);
    if (view.selected[page] === item.id) row.classList.add('is-selected');
    if (item.superseded) row.classList.add('is-dim');
    if (item.hidden) row.classList.add('is-hidden');  // DKS-59: shown on request, and marked as hidden
    // the pad's focus stays on this row when the list is drawn again (DovahHub's controller matches this id)
    row.dataset.meridianId = 'dks-' + page + '-' + item.id;
    const name = document.createElement('span');
    if (item.unread) {
      const dot = document.createElement('i');
      dot.className = 'dks__dot';
      name.appendChild(dot);
    }
    name.appendChild(document.createTextNode(item.title));
    const meta = document.createElement('span');
    meta.className = 'dks__meta';
    meta.textContent = item.meta || '';
    row.appendChild(name);
    row.appendChild(meta);
    row.addEventListener('click', function () {
      view.selected[page] = item.id;
      render();
    });
    return row;
  }

  function heading(list, key) {
    const p = document.createElement('p');
    p.className = 'dv-kicker dks__group-kicker';
    p.textContent = t(key);
    list.appendChild(p);
  }

  // DKS-55: the letters, a group a person
  function renderLetters(list, rows) {
    for (const chip of ui.querySelectorAll('[data-dks-box]')) {
      const on = chip.getAttribute('data-dks-box') === view.box;
      chip.classList.toggle('is-selected', on);
      chip.setAttribute('aria-pressed', on ? 'true' : 'false');
    }
    const groups = groupsFor(view.state, rows, view.box);
    if (!groups.length && rows.length && !(view.state.letters && view.state.letters.threads)) {
      // a DLL before 0.1.26 sends no threads: the plain list
      for (const item of rows) list.appendChild(listRow('letters', item));
      return rows.find(function (item) { return item.id === view.selected.letters; }) || null;
    }
    let selected = null;
    for (const group of groups) {
      const id = group.thread.id;
      const holds = group.rows.find(function (item) { return item.id === view.selected.letters; });
      if (holds) view.open[id] = true;  // the chosen letter's person stays open
      const head = document.createElement('button');
      head.type = 'button';
      head.classList.add('dv-row', 'dks__row', 'dks__group');
      head.classList.toggle('is-open', !!view.open[id]);
      head.dataset.meridianId = 'dks-letters-group-' + id;
      const name = document.createElement('span');
      name.textContent = group.thread.name;
      const meta = document.createElement('span');
      meta.className = 'dks__meta';
      if (Number(group.thread.unread) > 0) {
        const dot = document.createElement('i');
        dot.className = 'dks__dot';
        meta.appendChild(dot);
      }
      meta.appendChild(document.createTextNode(threadMeta(group.thread)));
      head.appendChild(name);
      head.appendChild(meta);
      head.addEventListener('click', function () {
        view.open[id] = !view.open[id];
        if (!view.open[id] && holds) delete view.selected.letters;
        render();
      });
      list.appendChild(head);
      if (!view.open[id]) continue;
      for (const item of group.rows) {
        list.appendChild(listRow('letters', item, 'dks__row--sub'));
        if (item === holds) {
          selected = item;
          list.appendChild(cards.letters);  // its card under it, inside the group
        }
      }
    }
    return selected;
  }

  // DKS-62, DKS-63: the portraits, then the charters, each under its heading
  function renderWalls(list, rows) {
    const portraits = rows.filter(function (item) { return item.id.indexOf('portrait:') === 0; });
    const charters = rows.filter(function (item) { return item.id.indexOf('portrait:') !== 0; });
    if (portraits.length) heading(list, 'Portraits');
    for (const item of portraits) list.appendChild(listRow('walls', item));
    if (charters.length) heading(list, 'Charters and deeds');
    for (const item of charters) list.appendChild(listRow('walls', item));
    return rows.find(function (item) { return item.id === view.selected.walls; }) || null;
  }

  // DKS-59: the Hall of Fame, pinned first, hidden ones on request
  function renderTrophies(list, rows) {
    const shown = hallRows(rows, view.showHidden);
    const pinned = shown.filter(function (item) { return item.pinned; });
    if (pinned.length) heading(list, 'Pinned');
    for (const item of pinned) list.appendChild(listRow('trophies', item));
    if (pinned.length && pinned.length < shown.length) heading(list, 'Newest first');
    for (const item of shown) if (!item.pinned) list.appendChild(listRow('trophies', item));
    const hidden = rows.filter(function (item) { return item.hidden; }).length;
    const toggle = pick('show-hidden');
    toggle.hidden = hidden === 0 && !view.showHidden;
    toggle.setAttribute('aria-checked', view.showHidden ? 'true' : 'false');
    pick('show-hidden-label').textContent = fill('Show hidden trophies ({0})', [hidden]);
    return shown.find(function (item) { return item.id === view.selected.trophies; }) || null;
  }

  function render() {
    const status = ui.querySelector('[data-dks="status"]');
    if (!view.state) return;
    status.hidden = true;
    for (const page of PAGES) {
      const p = panel(page);
      const on = !!(view.state.features && view.state.features[page]);
      const rows = rowsFor(view.state, page);
      p.querySelector('[data-dks="off"]').hidden = on;
      p.querySelector('[data-dks="empty"]').hidden = !on || rows.length > 0;
      // DKS-50: no writing with Letters turned off (the composer, if open, stays until it's closed)
      if (page === 'letters') {
        pick('write').hidden = !on || !pick('composer').hidden;
        if (!on) writeNote('');
      }
      if (page === 'letters') pick('boxes').hidden = !on || rows.length === 0;
      if (page === 'posters') pick('mark-row').hidden = !on;
      if (page === 'walls') pick('portrait-row').hidden = !on;
      const list = p.querySelector('[data-dks="list"]');
      list.after(cards[page]);  // back in its place before the list is drawn again
      list.textContent = '';
      let selected;
      if (page === 'letters') selected = renderLetters(list, rows);
      else if (page === 'walls') selected = renderWalls(list, rows);
      else if (page === 'trophies') selected = renderTrophies(list, rows);
      else {
        for (const item of rows) list.appendChild(listRow(page, item));
        selected = rows.find(function (item) { return item.id === view.selected[page]; }) || null;
      }
      card(page, selected);
    }
  }

  function refresh() {
    const asked = view.generation;
    mod.call('state', {}).then(function (reply) {
      if (asked !== view.generation) return;  // the last save's rows, answered after another save began loading
      if (!reply || reply.error) {
        const status = ui.querySelector('[data-dks="status"]');
        status.textContent = t("I couldn't reach DovahHub Keepsakes. Is it installed and loaded?");
        status.hidden = false;
        return;
      }
      view.state = reply;
      setLanguage(reply.language);
      applyWords();
      render();
    });
  }

  // ---- writing a letter (DKS-22): the DLL says who, what for and what it costs; the page only gathers the choice ----
  function pick(name) { return ui.querySelector('[data-dks="' + name + '"]'); }
  let writing = null;  // writeOptions' answer: people, purposes, homes, where they're writing, gold

  function writeWhy(text) {
    const why = pick('write-why');
    why.textContent = text || '';
    why.hidden = !text;
  }

  function writeCost() {
    if (!writing) return;
    const person = (writing.people || []).find(function (p) { return p.key === pick('write-to').value; });
    const gift = pick('write-purpose').value === 'gift';
    pick('write-gift').hidden = !gift;
    pick('write-home-row').hidden = pick('write-purpose').value !== 'invite';
    const gold = gift ? Number(pick('write-gold').value) : 0;
    pick('write-gold-value').textContent = String(gold);
    const slider = pick('write-gold');
    slider.style.setProperty('--dv-value', ((Number(slider.value) - Number(slider.min)) / Math.max(1, Number(slider.max) - Number(slider.min)) * 100) + '%');
    pick('write-cost').textContent = person ? fill('Postage: {0} gold', [person.postage]) + ' · ' + fill('Days on the road: {0}', [person.days]) : '';
  }

  function openComposer(person) {
    const asked = view.generation;
    mod.call('writeOptions', typeof person === 'string' ? { to: person } : {}).then(function (options) {
      if (asked !== view.generation) return;  // DKS-50: the last save's people, answered after another save began loading
      writing = options && !options.error ? options : { people: [], purposes: [] };
      // replaceChildren, not textContent: on DovahHub's choice button it empties the options and keeps the label
      const to = pick('write-to');
      to.replaceChildren();
      for (const person of writing.people || []) {
        const option = document.createElement('option');
        option.value = person.key;
        option.textContent = person.name;
        to.appendChild(option);
      }
      // DKS-55: Reply chose the person; the DLL says "to" when they can take a letter
      if (writing.to) to.value = writing.to;
      const purpose = pick('write-purpose');
      purpose.replaceChildren();
      for (const p of writing.purposes || []) {
        const option = document.createElement('option');
        option.value = p.value;
        option.textContent = p.label;
        purpose.appendChild(option);
      }
      const home = pick('write-home');
      home.replaceChildren();
      for (const h of writing.homes || []) {
        const option = document.createElement('option');
        option.value = h.key;
        option.textContent = h.name;
        home.appendChild(option);
      }
      const where = pick('write-where');
      where.textContent = writing.where || '';
      where.hidden = !writing.where;
      const gold = pick('write-gold');
      gold.max = String(Math.max(10, Number(writing.maxGift) || 10));
      pick('write-text').maxLength = Number(writing.maxText) || 600;
      writeWhy(writing.why);
      pick('write-send').disabled = !!writing.why;
      writeCost();
      pick('write').hidden = true;
      pick('composer').hidden = false;
      (writing.why ? pick('write-cancel') : to).focus();
    });
  }

  function closeComposer() {
    pick('composer').hidden = true;
    pick('write').hidden = !!(view.state && view.state.features && !view.state.features.letters);
    pick('write-text').value = '';
    writing = null;
  }

  pick('write-open').addEventListener('click', function () { openComposer(); });
  // DKS-64: a writing box for a table at home: the DLL closes DovahHub and lets the player aim at a table
  pick('writing-box').addEventListener('click', function () {
    const asked = view.generation;
    writeNote('');
    mod.call('writingBoxPlace', {}).then(function (reply) {
      if (asked === view.generation) writeNote(replyWords('writingBoxPlace', reply));
    });
  });
  // DKS-62: who can sit for a portrait, and ordering one
  let sitters = [];
  function portraitNote(text) {
    const note = pick('portrait-note');
    note.textContent = text || '';
    note.hidden = !text;
  }
  function sitterWhy() {
    const who = sitters.find(function (s) { return s.key === pick('portrait-who').value; });
    portraitNote(who ? who.why : '');
    pick('portrait-order').disabled = !who || !!who.why;
  }
  function loadSitters() {
    const asked = view.generation;
    mod.call('portraitOptions', {}).then(function (options) {
      if (asked !== view.generation) return;
      sitters = (options && Array.isArray(options.people)) ? options.people : [];
      // the painter's price and what the player has, as the DLL says them
      pick('portrait-cost').textContent = options && typeof options.cost === 'number'
        ? fill('A portrait costs {0} gold. You have {1}.', [options.cost, Number(options.gold) || 0]) : '';
      const who = pick('portrait-who');
      who.replaceChildren();
      for (const s of sitters) {
        const option = document.createElement('option');
        option.value = s.key;
        option.textContent = s.name;
        who.appendChild(option);
      }
      if (!sitters.length) {
        portraitNote(options && options.why ? options.why : '');
        pick('portrait-order').disabled = true;
      } else {
        sitterWhy();
      }
    });
  }
  pick('portrait-who').addEventListener('change', sitterWhy);
  pick('portrait-order').addEventListener('click', function () {
    const asked = view.generation;
    pick('portrait-order').disabled = true;
    mod.call('portraitOrder', { key: pick('portrait-who').value }).then(function (reply) {
      if (asked !== view.generation) return;
      const words = replyWords('portraitOrder', reply);
      portraitNote(words);
      setTimeout(loadSitters, 1500);  // the order is paid for a moment later, on the game thread
    });
  });
  for (const chip of ui.querySelectorAll('[data-dks-box]')) chip.addEventListener('click', function () {
    view.box = chip.getAttribute('data-dks-box');
    render();
  });
  pick('show-hidden').addEventListener('click', function () {
    view.showHidden = !view.showHidden;
    render();
  });
  // DKS-61: the wall the player looked at becomes a poster spot of the hold they stand in
  pick('mark-wall').addEventListener('click', function () {
    const asked = view.generation;
    const note = pick('mark-note');
    note.hidden = true;
    mod.call('posterMark', {}).then(function (reply) {
      if (asked !== view.generation) return;
      note.textContent = (reply && reply.said) || replyWords('posterMark', reply);
      note.hidden = !note.textContent;
    });
  });
  // DKS-50: a reply that it couldn't (not home, already placing, Letters off) is said under the buttons
  function writeNote(text) {
    const note = pick('write-note');
    note.textContent = text || '';
    note.hidden = !text;
  }
  pick('write-cancel').addEventListener('click', closeComposer);
  pick('write-to').addEventListener('change', writeCost);
  pick('write-purpose').addEventListener('change', writeCost);
  pick('write-gold').addEventListener('input', writeCost);
  pick('write-send').addEventListener('click', function () {
    const payload = { to: pick('write-to').value, purpose: pick('write-purpose').value, text: pick('write-text').value,
      gold: pick('write-purpose').value === 'gift' ? Number(pick('write-gold').value) : 0,
      home: pick('write-purpose').value === 'invite' ? pick('write-home').value : '' };
    pick('write-send').disabled = true;
    const asked = view.generation;
    mod.call('writeLetter', payload).then(function (reply) {
      pick('write-send').disabled = false;
      if (asked !== view.generation) return;  // DKS-50: the composer was closed when another save began loading
      if (!reply || reply.error) {
        writeWhy(reply && reply.error ? reply.error : t("I couldn't reach DovahHub Keepsakes. Is it installed and loaded?"));
        return;
      }
      closeComposer();
      if (reply.id) view.selected.letters = reply.id;
      refresh();
    });
  });

  for (const chip of ui.querySelectorAll('[data-dks-page]')) chip.addEventListener('click', function () { showPage(chip.getAttribute('data-dks-page')); });
  mod.onEvent(function (name) { if (name === 'tabShown') refresh(); });
  // another save is loading or a new game started: no row, card or selection of the last one stays on screen
  function forget() {
    forgetSave(view);
    closeComposer();  // a letter half-written in the last save isn't this one's
    for (const page of PAGES) {
      const list = panel(page).querySelector('[data-dks="list"]');
      list.after(cards[page]);
      list.textContent = '';
      card(page, null);
    }
  }

  mod.onPush(function (json) {
    if (json && json.reset) forget();
    if (json && json.open && PAGES.indexOf(json.open.page) >= 0) {
      // DKS-64: the writing box opens the letter form, not a letter
      if (json.open.page === 'letters' && json.open.item === 'write') {
        showPage('letters');
        openComposer();
      } else {
        view.selected[json.open.page] = json.open.item;
        showPage(json.open.page);
      }
    }
    if (json && json.refresh) refresh();
  });
  root.addEventListener('dovahhubLanguageChanged', refresh);
  showPage(current);
  refresh();
})(typeof globalThis !== 'undefined' ? globalThis : this);
