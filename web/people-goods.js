/* DHUB-125: what a person has, look only (a merchant's stock, or their own inventory when People inventories are
   on in Settings), and Find item across the merchants you know. Nothing here takes, moves or buys anything. Text
   goes in with setText. */
(function () {
  'use strict';
  const $ = function (id) { return document.getElementById(id); };
  const P = DovahHubI18n.phrase;
  const copy = document.querySelector('#person-detail-panel .hearth-companion-copy');
  const section = $('person-goods');
  const head = $('goods-head');
  const kindRail = $('goods-kinds');
  const list = $('goods-list');
  const note = $('goods-note');
  const stockChip = document.querySelector('[data-person-view="stock"]');
  const inventoryChip = document.querySelector('[data-person-view="inventory"]');
  const profileChip = document.querySelector('[data-person-view="profile"]');
  const KINDS = [['all', P('All')], ['weapons', P('Weapons')], ['apparel', P('Apparel')], ['potions', P('Potions')], ['food', P('Food')],
    ['ingredients', P('Ingredients')], ['books', P('Books')], ['scrolls', P('Scrolls')], ['soulgems', P('Soul Gems')], ['ammo', P('Ammunition')],
    ['keys', P('Keys')], ['other', P('Other')]];
  let view = 'profile';
  let current = null;
  let data = null;
  let kind = 'all';
  let token = 0;
  let inventoriesOn = false;

  function el(tag, cls, text) {
    const n = document.createElement(tag);
    if (cls) n.className = cls;
    if (text !== undefined) DovahHubI18n.setText(n, text);
    return n;
  }
  function clock(hour) { return String(hour).padStart(2, '0') + ':00'; }
  // A merchant's trading hours, from their faction: all day when the game sets none.
  function hours(start, end) {
    if (!(start >= 0) || !(end >= 0) || start === end || (start === 0 && end >= 24)) return P('Trades all day');
    return P('Trades from {0} to {1}', [clock(start), clock(end)]);
  }
  window.dovahhubTradeHours = hours;

  function goodsView() { return view === 'stock' || view === 'inventory'; }

  function request() {
    if (!current || !goodsView()) return;
    data = null;
    render();
    token += 1;
    if (typeof window.dovahhubGetPersonGoods === 'function') {
      window.dovahhubGetPersonGoods(JSON.stringify({ refId: current.refId, what: view, token: token }));
    }
  }

  function setView(next) {
    view = next;
    copy.classList.toggle('is-goods', goodsView());
    section.hidden = !goodsView();
    if (goodsView()) { kind = 'all'; request(); }
  }

  function itemRow(item) {
    const row = el('div', 'wf-goods-item');
    const text = el('div', 'wf-goods-item__text');
    text.appendChild(el('b', '', item.name));
    item.effects.forEach(function (effect) { text.appendChild(el('small', 'wf-goods-effect', effect)); });
    // DHUB-129: no price shown when the game gives none.
    row.append(text, el('span', 'wf-goods-item__value', item.value === null ? '' : P('{0} gold', [item.value])), el('span', 'wf-goods-item__count', '×' + item.count));
    return row;
  }

  function render() {
    list.replaceChildren();
    kindRail.replaceChildren();
    DovahHubI18n.setText(head, '');
    DovahHubI18n.setText(note, '');
    if (!current) return;
    if (!data) { list.appendChild(el('p', 'hearth-detail-note', P('Loading…'))); return; }
    if (data.error) {
      const why = { notMerchant: P('They don’t trade.'), noStock: P('Their stock isn’t kept anywhere the game can show.'),
        off: P('People’s inventories are off in Settings.'), gone: P('They’re no longer in the game.') }[data.error] || P('Nothing to show.');
      list.appendChild(el('p', 'hearth-detail-note', why));
      return;
    }
    const items = data.items;
    const parts = [P('Gold: {0}', [data.gold])];
    if (view === 'stock') parts.push(hours(data.start, data.end));
    parts.push(P('Look only: nothing is bought, sold or moved.'));
    DovahHubI18n.setText(head, DovahHubI18n.join(parts.reduce(function (all, part, i) { return i ? all.concat([' · ', part]) : [part]; }, [])));
    const counts = { all: items.length };
    items.forEach(function (item) { counts[item.kind] = (counts[item.kind] || 0) + 1; });
    KINDS.forEach(function (pair) {
      if (!counts[pair[0]]) return;
      const chip = el('button', 'hearth-filter-chip' + (kind === pair[0] ? ' is-selected' : ''));
      chip.type = 'button';
      chip.dataset.goodsKind = pair[0];
      chip.append(el('span', '', pair[1]), document.createTextNode(' '), el('small', '', '(' + counts[pair[0]] + ')'));
      chip.addEventListener('click', function () { kind = pair[0]; render(); });
      kindRail.appendChild(chip);
    });
    const shown = items.filter(function (item) { return kind === 'all' || item.kind === kind; });
    if (!shown.length) list.appendChild(el('p', 'hearth-detail-note', view === 'stock' ? P('Nothing in stock.') : P('They carry nothing.')));
    shown.forEach(function (item) { list.appendChild(itemRow(item)); });
    const notes = [];
    if (view === 'stock') notes.push(P('Stock is what the game has given them so far; it changes when they restock.'));
    if (items.some(function (item) { return item.kind === 'ingredients'; })) notes.push(P('Ingredients show no effects: those are yours to find.'));
    DovahHubI18n.setText(note, DovahHubI18n.join(notes.reduce(function (all, part, i) { return i ? all.concat([' ', part]) : [part]; }, [])));
  }

  window.dovahhubPersonGoods = function (reply) {
    if (!reply || reply.token !== token || !current || reply.refId !== current.refId || reply.what !== view) return;
    const text = function (v) { return typeof v === 'string' ? v : ''; };
    data = {
      error: text(reply.error),
      gold: Number.isFinite(reply.gold) ? reply.gold : 0,
      start: Number.isFinite(reply.start) ? reply.start : -1,
      end: Number.isFinite(reply.end) ? reply.end : -1,
      items: (Array.isArray(reply.items) ? reply.items : []).filter(function (i) { return i && typeof i.name === 'string' && i.name && !/^<.*>$/.test(i.name); }).map(function (i) {
        return { name: i.name, kind: text(i.kind) || 'other', count: Number.isFinite(i.count) ? i.count : 1, value: Number.isFinite(i.value) && i.value >= 0 ? i.value : null,
          effects: Array.isArray(i.effects) ? i.effects.filter(function (e) { return typeof e === 'string'; }) : [] };
      })
    };
    render();
  };

  document.querySelectorAll('[data-person-view]').forEach(function (chip) {
    chip.addEventListener('click', function () { setView(chip.dataset.personView); });
  });

  function updateChips() {
    const merchant = !!(current && current.roles && current.roles.merchant);
    stockChip.hidden = !merchant;
    inventoryChip.hidden = !(current && inventoriesOn && !current.unmet);
    if ((view === 'stock' && stockChip.hidden) || (view === 'inventory' && inventoryChip.hidden)) profileChip.click();
  }

  // From showPersonDetails, whenever the selected person changes.
  window.dovahhubGoodsPerson = function (person) {
    const changed = !current || !person || current.id !== person.id;
    current = person || null;
    updateChips();
    if (changed && goodsView()) request();
  };

  // ---- Find item: by name or effect, across every merchant you know (and people's inventories, when on). ----
  const modeChips = document.querySelectorAll('[data-people-mode]');
  const findSection = $('people-find');
  const findInput = $('find-item-search');
  const findInventories = $('find-item-inventories');
  const findStatus = $('find-item-status');
  const findResults = $('find-item-results');
  const peopleOnly = ['people-filter-rail', 'people-role-rail', 'people-list', 'portrait-studio'].map($).concat([$('people-search').closest('label')]);
  let findToken = 0;
  let findTimer = null;

  function setMode(mode) {
    modeChips.forEach(function (chip) {
      const on = chip.dataset.peopleMode === mode;
      chip.classList.toggle('is-selected', on);
      chip.setAttribute('aria-pressed', on ? 'true' : 'false');
    });
    peopleOnly.forEach(function (node) { if (node) node.hidden = mode === 'find'; });
    findSection.hidden = mode !== 'find';
    if (mode === 'find') findInput.focus();
  }
  modeChips.forEach(function (chip) { chip.addEventListener('click', function () { setMode(chip.dataset.peopleMode); }); });

  function search() {
    const query = findInput.value.trim();
    findResults.replaceChildren();
    if (query.length < 2) { DovahHubI18n.setText(findStatus, P('By name or by effect, like “robe” or “fortify alteration”.')); return; }
    DovahHubI18n.setText(findStatus, P('Searching…'));
    findToken += 1;
    const inventories = inventoriesOn && findInventories.getAttribute('aria-checked') === 'true';
    if (typeof window.dovahhubFindItem === 'function') window.dovahhubFindItem(JSON.stringify({ query: query, inventories: inventories, token: findToken }));
  }
  findInput.addEventListener('input', function () { clearTimeout(findTimer); findTimer = setTimeout(search, 350); });
  findInventories.addEventListener('click', function () {
    findInventories.setAttribute('aria-checked', findInventories.getAttribute('aria-checked') === 'true' ? 'false' : 'true');
    search();
  });

  window.dovahhubFoundItems = function (reply) {
    if (!reply || reply.token !== findToken) return;
    const items = Array.isArray(reply.items) ? reply.items : [];
    const merchants = Number.isFinite(reply.merchants) ? reply.merchants : 0;
    const status = [items.length ? P('{0} items', [items.length]) : P('No item matches.'), P('across the {0} merchants you know', [merchants])];
    if (reply.inventories) status.push(P('and {0} people’s inventories', [Number.isFinite(reply.people) ? reply.people : 0]));
    DovahHubI18n.setText(findStatus, DovahHubI18n.join(status.reduce(function (all, part, i) { return i ? all.concat([' ', part]) : [part]; }, [])));
    findResults.replaceChildren();
    items.forEach(function (item) {
      if (!item || typeof item.name !== 'string') return;
      const block = el('div', 'wf-find-item');
      block.appendChild(el('b', '', item.name));
      (Array.isArray(item.effects) ? item.effects : []).forEach(function (effect) { if (typeof effect === 'string') block.appendChild(el('small', 'wf-goods-effect', effect)); });
      (Array.isArray(item.who) ? item.who : []).forEach(function (who) {
        if (!who || typeof who.id !== 'string') return;
        const row = el('button', 'wf-find-who');
        row.type = 'button';
        const name = el('span', '', who.name || '');
        if (who.where) name.appendChild(el('em', '', ' · ' + who.where));
        const value = Number.isFinite(who.value) && who.value >= 0 ? [P('{0} gold', [who.value])] : [];
        if (who.count > 1) value.push(' ×' + who.count);
        if (who.source === 'inventory') {
          if (value.length) value.push(' · ');
          value.push(P('carried'));
        }
        row.append(name, el('em', 'wf-find-who__value', DovahHubI18n.join(value)));
        row.addEventListener('click', function () {
          setMode('people');
          if (typeof window.dovahhubSelectPerson === 'function') window.dovahhubSelectPerson(who.id);
        });
        block.appendChild(row);
      });
      findResults.appendChild(block);
    });
  };

  // From Settings and the People snapshot: people's inventories, look only.
  window.dovahhubPeopleInventories = function (on) {
    inventoriesOn = !!on;
    $('find-item-inventories-row').hidden = !inventoriesOn;
    updateChips();
  };
  setMode('people');
  DovahHubI18n.setText(findStatus, P('By name or by effect, like “robe” or “fortify alteration”.'));
})();
