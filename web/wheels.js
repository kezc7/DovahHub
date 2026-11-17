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
    if (text !== undefined) DovahHubI18n.setText(n, text);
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
  const P = DovahHubI18n.phrase, N = DovahHubI18n.native;
  function dotted(parts) {
    const joined = [];
    parts.filter(function (part) { return part && String(part); }).forEach(function (part, i) { if (i) joined.push(' · '); joined.push(part); });
    return DovahHubI18n.join(joined);
  }
  function edit(payload) {
    if (pending || typeof window.dovahhubWheelEdit !== 'function') return;
    pending = true;
    message = P('Working…');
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
    if (entry.action) return entry.action.registered ? entry.action.name : P('{0} (mod not loaded)', [entry.action.name]);
    if (entry.items.length) return entry.items[0].name;
    return P('Empty');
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
      DovahHubI18n.setText($('wheels-title'), DovahHubI18n.message("s_45e561a630c5"));
      DovahHubI18n.setText($('wheels-sub'), '');
      body.appendChild(el('p', 'hearth-detail-note', state && state.why ? state.why : DovahHubI18n.message("s_d8310c882ab2")));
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
      label.append(el('b', '', (wheel.name || DovahHubI18n.message("s_dd04ce93fd45", [wheel.index + 1]))), el('small', '', dotted([
        wheel.entries.length === 1 ? P('{0} slot', [wheel.entries.length]) : P('{0} slots', [wheel.entries.length]),
        wheel.index === state.active ? P('Current') : '',
        wheel.managed ? (wheel.owner ? P('Kept by {0}', [wheel.owner]) : P('Kept by another mod')) : ''
      ])));
      row.appendChild(label);
      row.addEventListener('click', function () { chosen = wheel.index; slot = -1; render(); });
      list.appendChild(row);
    });

    const wheel = wheels[chosen];
    if (!wheel) {
      DovahHubI18n.setText($('wheels-title'), DovahHubI18n.message("s_3fdcb668f421"));
      DovahHubI18n.setText($('wheels-sub'), '');
      return;
    }
    const editable = !wheel.managed && !state.busy && !pending;
    DovahHubI18n.setText($('wheels-title'), ((wheel.name || DovahHubI18n.message("s_dd04ce93fd45", [wheel.index + 1]))));
    DovahHubI18n.setText($('wheels-sub'), dotted([state.host, wheel.layout ? (wheel.layout === 'circle' ? P('Drawn as a circle') : P('Drawn as a square')) : '',
      wheel.managed ? (wheel.owner ? P('Kept by {0}, so it can’t be changed here', [wheel.owner]) : P('Kept by another mod, so it can’t be changed here')) : '']));
    if (state.busy) body.appendChild(el('p', 'hearth-detail-note', DovahHubI18n.message("s_9e23ea543395")));
    if (message) body.appendChild(el('p', 'hearth-item-action-status ' + (messageOk ? 'is-ok' : 'is-warning'), N(message)));

    if (dovahWheel() && !wheel.managed) {
      const tools = el('div', 'wf-wheels-tools');
      const name = el('input', 'wf-wheels-name');
      name.type = 'text';
      name.maxLength = 48;
      name.value = wheel.name || '';
      DovahHubI18n.setAttribute(name, 'aria-label', DovahHubI18n.message("s_5335cb8a7c18"));
      const rename = button(DovahHubI18n.message("s_d3f4cb898fbe"), function () {
        const value = name.value.trim();
        if (value && value !== wheel.name) edit({ op: 'rename', wheel: wheel.index, name: value });
      }, !editable);
      name.addEventListener('keydown', function (event) { if (event.key === 'Enter') { event.preventDefault(); rename.click(); } });
      const layout = window.DovahHubChoices.create();  // DHUB-135: a dropdown button, never a <select>
      layout.classList.add('wf-wheels-layout');
      DovahHubI18n.setAttribute(layout, 'aria-label', DovahHubI18n.message("s_972ad8d8a503"));
      [['square', P('Square')], ['circle', P('Circle')]].forEach(function (pair) {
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
      DovahHubI18n.setAttribute(card, 'aria-label', DovahHubI18n.message("s_4721f2da8fd0", [index + 1, slotLabel(entry)]));
      card.addEventListener('click', function () { slot = index; render(); });
      grid.appendChild(card);
    });
    body.appendChild(grid);
    const actions = el('div', 'wf-wardrobe-buttons');
    actions.appendChild(button(DovahHubI18n.message("s_5795a0c724a4"), function () { slot = wheel.entries.length; edit({ op: 'addSlot', wheel: wheel.index }); }, !editable));
    if (dovahWheel()) actions.appendChild(button(DovahHubI18n.message("s_398344397666"), function () { edit({ op: 'try' }); }, state.busy || pending));
    body.appendChild(actions);

    renderSlot(side, wheel, editable);
  }

  function renderSlot(side, wheel, editable) {
    const entry = wheel.entries[slot];
    side.appendChild(el('div', 'hearth-detail-kicker', entry ? DovahHubI18n.message("s_156e5b6d2222", [slot + 1]) : DovahHubI18n.message("s_766556d1b985")));
    if (!entry) {
      side.appendChild(el('p', 'hearth-detail-note', wheel.entries.length ? DovahHubI18n.message("s_906ccd09ed41") : DovahHubI18n.message("s_bf6321fef9d5")));
      return;
    }
    side.appendChild(el('h2', '', slotLabel(entry)));
    if (entry.action && !entry.action.registered) {
      side.appendChild(el('p', 'hearth-detail-note', DovahHubI18n.message("s_68fa32d58483")));
    }
    const buttons = el('div', 'wf-wardrobe-buttons');
    const full = entry.items.length > 0 || !!entry.action;
    if (full) buttons.appendChild(button(DovahHubI18n.message("s_719ea396ad92"), function () { edit({ op: 'clear', wheel: wheel.index, entry: slot }); }, !editable));
    else buttons.appendChild(button(DovahHubI18n.message("s_74927ba90db3"), function () { edit({ op: 'removeSlot', wheel: wheel.index, entry: slot }); slot = -1; }, !editable));
    side.appendChild(buttons);
    if (wheel.managed) return;

    side.appendChild(el('div', 'hearth-detail-kicker', DovahHubI18n.message("s_595ae04a343f")));
    const find = el('input', 'wf-wheels-search');
    find.type = 'search';
    DovahHubI18n.setAttribute(find, "placeholder", DovahHubI18n.message("s_d25c9140ca0b"));
    find.value = search;
    DovahHubI18n.setAttribute(find, 'aria-label', DovahHubI18n.message("s_6a56c9f337fc"));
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
      if (!matches.length) results.appendChild(el('p', 'hearth-detail-note', carried().length ? DovahHubI18n.message("s_86a27630594c") : DovahHubI18n.message("s_4e5985717825")));
      else if (matches.length > 40) results.appendChild(el('p', 'hearth-detail-note', DovahHubI18n.message("s_c5119230185f", [matches.length - 40])));
    };
    find.addEventListener('input', function () { search = find.value; fill(); });
    fill();

    if (!dovahWheel()) return;
    side.appendChild(el('div', 'hearth-detail-kicker', DovahHubI18n.message("s_9645fbae7a6a")));
    const offered = Array.isArray(state.actions) ? state.actions : [];
    if (!offered.length) {
      side.appendChild(el('p', 'hearth-detail-note', DovahHubI18n.message("s_7dd684166eef")));
      return;
    }
    const actionList = el('div', 'wf-wheels-items');
    offered.forEach(function (action) {
      const current = entry.action && entry.action.id === action.id;
      const row = button(current ? DovahHubI18n.message("s_48f744195980", [action.name]) : action.name, function () {
        edit({ op: 'action', wheel: wheel.index, entry: slot, action: action.id });
      }, !editable || current, 'wf-wheels-item');
      if (action.mod) row.appendChild(el('small', '', action.mod));
      if (action.description) DovahHubI18n.setAttribute(row, "title", action.description);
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
