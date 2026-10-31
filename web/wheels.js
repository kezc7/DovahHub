/* Wheels: DovahWheel's wheels (Wheeler Refined's when DovahWheel isn't there), edited with the mouse:
   names, layouts, slots, items from what you carry, and the actions other mods offer. Wheels another
   mod keeps are shown but not changed. Text goes in with textContent. */
(function () {
  'use strict';
  const $ = function (id) { return document.getElementById(id); };
  const route = document.querySelector('[data-route-panel="wheels"]');
  const tab = $('wheels-tab');
  let state = null;
  let chosen = -1;
  let slot = -1;
  let search = '';
  let pending = false;
  let message = '';
  let messageOk = true;

  function el(tag, cls, text) {
    const n = document.createElement(tag);
    if (cls) n.className = cls;
    if (text !== undefined) n.textContent = text;
    return n;
  }
  function button(label, handler, disabled, cls) {
    const node = el('button', cls || 'hearth-proof-button', label);
    node.type = 'button';
    node.disabled = !!disabled;
    node.addEventListener('click', handler);
    return node;
  }
  function shown() { return route && !route.hidden; }
  function dovahWheel() { return !!state && state.host === 'DovahWheel'; }

  function request() {
    if (typeof window.dovahhubWheelGet === 'function') window.dovahhubWheelGet('{}');
  }
  function edit(payload) {
    if (pending || typeof window.dovahhubWheelEdit !== 'function') return;
    pending = true;
    message = 'Working…';
    messageOk = true;
    window.dovahhubWheelEdit(JSON.stringify(payload));
    render();
  }

  // What you carry that can go on a wheel: the Inventory tab's list, one row per thing.
  function carried() {
    const items = typeof latestItems !== 'undefined' && Array.isArray(latestItems) ? latestItems : [];
    const seen = {};
    return items.filter(function (item) {
      if (!item || !/^\d+$/.test(String(item.formId)) || seen[item.formId]) return false;
      seen[item.formId] = true;
      return true;
    });
  }

  function slotLabel(entry) {
    if (entry.action) return entry.action.registered ? entry.action.name : entry.action.name + ' (mod not loaded)';
    if (entry.items.length) return entry.items[0].name;
    return 'Empty';
  }

  function render() {
    if (!shown()) return;
    const list = $('wheels-list');
    const body = $('wheels-body');
    const side = $('wheels-side');
    list.replaceChildren();
    body.replaceChildren();
    side.replaceChildren();
    if (!state || !state.available) {
      $('wheels-title').textContent = 'Wheels';
      $('wheels-sub').textContent = '';
      body.appendChild(el('p', 'hearth-detail-note', state && state.why ? state.why : 'Reading your wheels…'));
      return;
    }
    const wheels = state.wheels;
    if (chosen < 0 || chosen >= wheels.length) {
      chosen = wheels[state.active] ? state.active : 0;
      slot = -1;
    }
    wheels.forEach(function (wheel) {
      const row = el('button', 'hearth-rail-item' + (wheel.index === chosen ? ' is-selected' : ''));
      row.type = 'button';
      row.dataset.meridianId = 'wheel-' + wheel.index;
      row.setAttribute('aria-pressed', wheel.index === chosen ? 'true' : 'false');
      const label = el('span');
      label.append(el('b', '', wheel.name || 'Wheel ' + (wheel.index + 1)), el('small', '', [
        wheel.entries.length + ' slot' + (wheel.entries.length === 1 ? '' : 's'),
        wheel.index === state.active ? 'Current' : '',
        wheel.managed ? 'Kept by ' + (wheel.owner || 'another mod') : ''
      ].filter(Boolean).join(' · ')));
      row.appendChild(label);
      row.addEventListener('click', function () { chosen = wheel.index; slot = -1; render(); });
      list.appendChild(row);
    });

    const wheel = wheels[chosen];
    if (!wheel) {
      $('wheels-title').textContent = 'No wheels yet';
      $('wheels-sub').textContent = '';
      return;
    }
    const editable = !wheel.managed && !state.busy && !pending;
    $('wheels-title').textContent = wheel.name || 'Wheel ' + (wheel.index + 1);
    $('wheels-sub').textContent = [state.host, wheel.layout ? (wheel.layout === 'circle' ? 'Drawn as a circle' : 'Drawn as a square') : '',
      wheel.managed ? 'Kept by ' + (wheel.owner || 'another mod') + ', so it can’t be changed here' : ''].filter(Boolean).join(' · ');
    if (state.busy) body.appendChild(el('p', 'hearth-detail-note', 'Close the wheel first: it is open or being edited.'));
    if (message) body.appendChild(el('p', 'hearth-item-action-status ' + (messageOk ? 'is-ok' : 'is-warning'), message));

    if (dovahWheel() && !wheel.managed) {
      const tools = el('div', 'wf-wheels-tools');
      const name = el('input', 'wf-wheels-name');
      name.type = 'text';
      name.maxLength = 48;
      name.value = wheel.name || '';
      name.setAttribute('aria-label', 'Wheel name');
      const rename = button('Rename', function () {
        const value = name.value.trim();
        if (value && value !== wheel.name) edit({ op: 'rename', wheel: wheel.index, name: value });
      }, !editable);
      name.addEventListener('keydown', function (event) { if (event.key === 'Enter') { event.preventDefault(); rename.click(); } });
      const layout = el('select', 'hearth-select wf-wheels-layout');
      layout.setAttribute('aria-label', 'Layout');
      [['square', 'Square'], ['circle', 'Circle']].forEach(function (pair) {
        const option = el('option', '', pair[1]);
        option.value = pair[0];
        layout.appendChild(option);
      });
      layout.value = wheel.layout === 'circle' ? 'circle' : 'square';
      layout.disabled = !editable;
      layout.addEventListener('change', function () { edit({ op: 'layout', wheel: wheel.index, layout: layout.value }); });
      tools.append(name, rename, layout);
      body.appendChild(tools);
    }

    const grid = el('div', 'wf-wheels-slots');
    wheel.entries.forEach(function (entry, index) {
      const card = el('button', 'wf-wheels-slot' + (index === slot ? ' is-selected' : '') + (entry.items.length || entry.action ? '' : ' is-empty') +
        (entry.action && !entry.action.registered ? ' is-missing' : ''));
      card.type = 'button';
      card.dataset.meridianId = 'wheel-slot-' + index;
      card.append(el('small', '', String(index + 1) + (entry.action ? ' · action' : '')), el('span', '', slotLabel(entry)));
      card.setAttribute('aria-label', 'Slot ' + (index + 1) + ': ' + slotLabel(entry));
      card.addEventListener('click', function () { slot = index; render(); });
      grid.appendChild(card);
    });
    body.appendChild(grid);
    const actions = el('div', 'wf-wardrobe-buttons');
    actions.appendChild(button('Add a slot', function () { slot = wheel.entries.length; edit({ op: 'addSlot', wheel: wheel.index }); }, !editable));
    if (dovahWheel()) actions.appendChild(button('Try the wheel', function () { edit({ op: 'try' }); }, state.busy || pending));
    body.appendChild(actions);

    renderSlot(side, wheel, editable);
  }

  function renderSlot(side, wheel, editable) {
    const entry = wheel.entries[slot];
    side.appendChild(el('div', 'hearth-detail-kicker', entry ? 'Slot ' + (slot + 1) : 'Pick a slot'));
    if (!entry) {
      side.appendChild(el('p', 'hearth-detail-note', wheel.entries.length ? 'Pick a slot to fill it or change it.' : 'This wheel has no slots yet.'));
      return;
    }
    side.appendChild(el('h2', '', slotLabel(entry)));
    if (entry.action && !entry.action.registered) {
      side.appendChild(el('p', 'hearth-detail-note', 'The mod that offers this action isn’t loaded, so the slot draws empty until it is.'));
    }
    const buttons = el('div', 'wf-wardrobe-buttons');
    const full = entry.items.length > 0 || !!entry.action;
    if (full) buttons.appendChild(button('Clear', function () { edit({ op: 'clear', wheel: wheel.index, entry: slot }); }, !editable));
    else buttons.appendChild(button('Remove slot', function () { edit({ op: 'removeSlot', wheel: wheel.index, entry: slot }); slot = -1; }, !editable));
    side.appendChild(buttons);
    if (wheel.managed) return;

    side.appendChild(el('div', 'hearth-detail-kicker', 'Put an item here'));
    const find = el('input', 'wf-wheels-search');
    find.type = 'search';
    find.placeholder = 'Search what you carry…';
    find.value = search;
    find.setAttribute('aria-label', 'Search what you carry');
    side.appendChild(find);
    const results = el('div', 'wf-wheels-items');
    side.appendChild(results);
    const fill = function () {
      results.replaceChildren();
      const query = search.toLowerCase();
      const matches = carried().filter(function (item) { return !query || item.name.toLowerCase().indexOf(query) >= 0; });
      matches.slice(0, 40).forEach(function (item) {
        const row = button(item.name, function () { edit({ op: 'add', wheel: wheel.index, entry: slot, formId: String(item.formId) }); }, !editable, 'wf-wheels-item');
        row.appendChild(el('small', '', item.category));
        results.appendChild(row);
      });
      if (!matches.length) results.appendChild(el('p', 'hearth-detail-note', carried().length ? 'Nothing you carry matches.' : 'Open the Inventory tab once to list what you carry.'));
      else if (matches.length > 40) results.appendChild(el('p', 'hearth-detail-note', (matches.length - 40) + ' more: search to narrow it down.'));
    };
    find.addEventListener('input', function () { search = find.value; fill(); });
    fill();

    if (!dovahWheel()) return;
    side.appendChild(el('div', 'hearth-detail-kicker', 'Put an action here'));
    const offered = Array.isArray(state.actions) ? state.actions : [];
    if (!offered.length) {
      side.appendChild(el('p', 'hearth-detail-note', 'No mod offers an action yet. (Before DovahWheel 0.1.6 only actions already on a wheel are listed here.)'));
      return;
    }
    const actionList = el('div', 'wf-wheels-items');
    offered.forEach(function (action) {
      const current = entry.action && entry.action.id === action.id;
      const row = button(current ? action.name + ' (here)' : action.name, function () {
        edit({ op: 'action', wheel: wheel.index, entry: slot, action: action.id });
      }, !editable || current, 'wf-wheels-item');
      if (action.mod) row.appendChild(el('small', '', action.mod));
      if (action.description) row.title = action.description;
      actionList.appendChild(row);
    });
    side.appendChild(actionList);
  }

  // Every wheel send, from the editor dialog's handler.
  window.dovahhubWheelsTab = function (next) {
    pending = false;
    state = next;
    if (tab) tab.hidden = !(next && next.available);
    // A send without a message clears the last one (and "Working…").
    message = next && typeof next.message === 'string' ? next.message : '';
    messageOk = !next || next.ok !== false;
    render();
  };
  window.dovahhubWheelsEnter = function () { message = ''; render(); request(); };
})();
