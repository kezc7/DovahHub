(function () {
  'use strict';
  const byId = function (id) { return document.getElementById('player-outfit-' + id); };
  let state = { available: false, epoch: 0, inventoryVersion: 0, inventory: [], presets: [], player: { name: DovahHubI18n.phrase('Player'), refId: 0, loaded: false } };
  let draft = null;
  let pending = false;
  let armedDelete = 0;
  function busy() { return pending || state.working || !state.available; }
  function say(text, ok) {
    DovahHubI18n.setText(byId('status'), DovahHubI18n.result(text || ''));
    byId('status').className = 'hearth-item-action-status' + (text ? ok === false ? ' is-warning' : ' is-ok' : '');
  }
  function button(label, action, disabled) {
    const el = document.createElement('button');
    el.type = 'button'; el.className = 'hearth-proof-button wf-wardrobe-small';
    DovahHubI18n.setText(el, label); el.disabled = !!disabled;
    el.addEventListener('click', action); return el;
  }
  function send(request) {
    if (busy()) return;
    if (typeof window.dovahhubPlayerOutfitChange !== 'function') { say(DovahHubI18n.message("s_109d593e89d7"), false); return; }
    pending = true; say(DovahHubI18n.message("s_13b7bfcac438")); render();
    window.dovahhubPlayerOutfitChange(JSON.stringify(Object.assign({}, request, { epoch: state.epoch, inventoryVersion: state.inventoryVersion })));
  }
  function edit(preset) {
    draft = { id: preset ? preset.id : 0, tokens: new Set(), missing: [] };
    if (preset) preset.pieces.forEach(function (p) {
      if (p.available) draft.tokens.add(p.token); else draft.missing.push(p.name);
    });
    byId('name').value = preset ? preset.name : '';
    byId('search').value = ''; say(''); render(); byId('name').focus();
  }
  function renderChoices() {
    const focusedToken = document.activeElement && document.activeElement.dataset.playerOutfitToken;
    byId('selected').replaceChildren();
    const selected = state.inventory.filter(function (item) { return draft.tokens.has(item.token); });
    selected.forEach(function (item) {
      const row = document.createElement('div'); row.className = 'wf-wardrobe-item';
      const name = document.createElement('span'); DovahHubI18n.setText(name, item.name);
      row.append(name, button(DovahHubI18n.message("s_e963907dac5c"), function () { draft.tokens.delete(item.token); render(); }, busy()));
      byId('selected').appendChild(row);
    });
    DovahHubI18n.setText(byId('missing'), (draft.missing.length ? DovahHubI18n.message("s_ae615295fc39", [draft.missing.join(', ')]) : ''));
    byId('drop-missing').hidden = !draft.missing.length;
    byId('drop-missing').disabled = busy();
    const query = byId('search').value.trim().toLocaleLowerCase();
    const matches = state.inventory.filter(function (item) { return item.name.toLocaleLowerCase().includes(query); });
    DovahHubI18n.setText(byId('count'), DovahHubI18n.message("s_8f042428b37e", [selected.length, matches.length, matches.length > 150 ? DovahHubI18n.message("s_6d4ad230d0a0") : '']));
    byId('inventory').replaceChildren();
    matches.slice(0, 150).forEach(function (item) {
      const label = document.createElement('label'); label.className = 'wf-family-check';
      const check = document.createElement('input'); check.type = 'checkbox'; check.checked = draft.tokens.has(item.token);
      check.dataset.playerOutfitToken = String(item.token);
      check.disabled = busy() || item.blocked;
      check.addEventListener('change', function () { if (check.checked) draft.tokens.add(item.token); else draft.tokens.delete(item.token); render(); });
      const name = document.createElement('span'); DovahHubI18n.setText(name, DovahHubI18n.join([item.name, item.worn ? DovahHubI18n.ui(' · worn') : '', item.blocked ? DovahHubI18n.ui(' · unavailable for presets') : '']));
      label.append(check, name); byId('inventory').appendChild(label);
    });
    if (focusedToken !== undefined) {
      const next = Array.from(byId('inventory').querySelectorAll('input')).find(function (el) { return el.dataset.playerOutfitToken === focusedToken; });
      if (next) next.focus({ preventScroll: true });
    }
    byId('save').disabled = busy() || !byId('name').value.trim() || !selected.length || selected.length > 64 || !!draft.missing.length;
  }
  // Everyday / Town / Home / Bed, as for companions.
  const AUTO_ROWS = [
    { label: DovahHubI18n.message("s_bdcc12ca78f9"), none: DovahHubI18n.message("s_d223d9681acd") },
    { label: DovahHubI18n.message("s_5d9c113b57b1"), none: DovahHubI18n.message("s_1a2b35aa3963") },
    { label: DovahHubI18n.message("s_70f8bb9a8a53"), none: DovahHubI18n.message("s_1a2b35aa3963") },
    { label: DovahHubI18n.message("s_1a706e2365dd"), none: DovahHubI18n.message("s_1a2b35aa3963") }
  ];
  function autoState() {
    const a = state.auto || {};
    return { enabled: a.enabled === true, slots: Array.isArray(a.slots) && a.slots.length === 4 ? a.slots.slice() : [0, 0, 0, 0], situation: Number.isInteger(a.situation) ? a.situation : -1, message: typeof a.message === 'string' ? a.message : '' };
  }
  function sendAuto(enabled, slots) { send({ action: 'auto', enabled: enabled, slots: slots }); }
  function renderAuto() {
    const a = autoState();
    const box = byId('auto-slots');
    const focused = document.activeElement && box.contains(document.activeElement) ? document.activeElement.dataset.slot : '';
    box.replaceChildren();
    const presets = state.presets.slice().sort(function (x, y) { return x.name.localeCompare(y.name); });
    byId('auto-need').classList.toggle('is-needed', !presets.length);
    byId('auto-on').checked = a.enabled;
    byId('auto-on').disabled = busy() || !presets.length;
    DovahHubI18n.setText(byId('auto-status'), (!a.enabled ? DovahHubI18n.message("s_ff921ad52cc6") : DovahHubI18n.join([
      AUTO_ROWS[a.situation] ? DovahHubI18n.phrase('Detected: {0}. ', [AUTO_ROWS[a.situation].label]) : '',
      DovahHubI18n.result(a.message || (state.inCombat ? 'Leave combat before changing outfits.' : 'Changes apply after you close DovahHub. Keep the assigned clothes in your inventory.'))])));
    AUTO_ROWS.forEach(function (row, index) {
      const label = document.createElement('label');
      const usedHere = a.slots[index] && presets.some(function (p) { return p.id === a.slots[index]; });
      const now = a.enabled && a.situation === index && (index === 0 || usedHere);
      const nowEveryday = a.enabled && index === 0 && a.situation > 0 && !(a.slots[a.situation] && presets.some(function (p) { return p.id === a.slots[a.situation]; }));
      label.className = 'wf-wardrobe-situation' + (now || nowEveryday ? ' is-now' : '');
      const name = document.createElement('span');
      DovahHubI18n.setText(name, row.label);
      if (now || nowEveryday) { const mark = document.createElement('small'); DovahHubI18n.setText(mark, DovahHubI18n.message("s_c9bc849a968f")); name.appendChild(mark); }
      const select = window.DovahHubChoices.create();
      select.classList.add('hearth-select'); select.dataset.slot = String(index);  // DHUB-180: keeps wf-choice-button
      DovahHubI18n.setAttribute(select, 'aria-label', DovahHubI18n.message("s_c62a7dc8c743", [row.label]));
      [[0, row.none]].concat(presets.map(function (p) { return [p.id, p.name]; })).forEach(function (option) {
        const el = document.createElement('option'); el.value = String(option[0]); DovahHubI18n.setText(el, option[1]); select.appendChild(el);
      });
      select.value = String(usedHere ? a.slots[index] : 0);
      select.disabled = busy() || !presets.length;
      select.addEventListener('change', function () { const slots = autoState().slots; slots[index] = Number(select.value); sendAuto(autoState().enabled, slots); });
      label.append(name, select);
      box.appendChild(label);
      if (focused === String(index)) select.focus({ preventScroll: true });
    });
  }
  function render() {
    byId('list').replaceChildren();
    if (!state.presets.length) {
      const empty = document.createElement('p'); empty.className = 'wf-wardrobe-empty'; DovahHubI18n.setText(empty, DovahHubI18n.message("s_d5f231190b80")); byId('list').appendChild(empty);
    }
    state.presets.forEach(function (preset) {
      const row = document.createElement('div'); row.className = 'wf-wardrobe-row';
      const label = document.createElement('div'); label.className = 'wf-wardrobe-row-name';
      const name = document.createElement('b'); DovahHubI18n.setText(name, preset.name);
      const info = document.createElement('small'); const missing = preset.pieces.filter(function (p) { return !p.available; }).length;
      DovahHubI18n.setText(info, DovahHubI18n.join([DovahHubI18n.join([preset.pieces.length, (preset.pieces.length === 1 ? DovahHubI18n.message("s_a82e93c7fbd2") : DovahHubI18n.message("s_0548602a2e8d"))]), (missing ? DovahHubI18n.join([DovahHubI18n.join([' · ', missing]), DovahHubI18n.message("s_6b0e1caba554")]) : '')])); label.append(name, info);
      const actions = document.createElement('div'); actions.className = 'wf-wardrobe-row-buttons';
      actions.append(button(DovahHubI18n.message("s_d764961a0190"), function () { send({ action: 'equip', id: preset.id }); }, busy() || !!missing || !!state.inCombat),
        button(DovahHubI18n.message("s_5301648dcf6b"), function () { edit(preset); }, busy()),
        button(armedDelete === preset.id ? DovahHubI18n.message("s_34c8cb55fda5") : DovahHubI18n.message("s_f6fdbe48dc54"), function () {
          if (armedDelete !== preset.id) { armedDelete = preset.id; render(); return; }
          armedDelete = 0; send({ action: 'remove', id: preset.id });
        }, busy()));
      row.append(label, actions); byId('list').appendChild(row);
    });
    byId('new').disabled = busy();
    byId('refresh').disabled = pending || !!state.working;
    byId('capture').disabled = busy() || !byId('capture-name').value.trim();
    byId('empty').hidden = true; byId('fields').hidden = !draft; byId('auto').hidden = !!draft;
    renderAuto();
    byId('name').disabled = busy(); byId('search').disabled = busy();
    byId('use-worn').disabled = busy(); byId('cancel').disabled = pending || !!state.working;
    if (draft) renderChoices();
  }
  byId('new').addEventListener('click', function () { edit(null); });
  byId('auto-on').addEventListener('change', function () { sendAuto(byId('auto-on').checked, autoState().slots); });
  byId('capture-name').addEventListener('input', function () { byId('capture').disabled = busy() || !byId('capture-name').value.trim(); });
  byId('capture').addEventListener('click', function () { send({ action: 'capture', name: byId('capture-name').value.trim() }); });
  byId('refresh').addEventListener('click', function () { if (window.dovahhubPlayerOutfitsGet) window.dovahhubPlayerOutfitsGet('{}'); });
  byId('name').addEventListener('input', function () { if (draft) byId('save').disabled = busy() || !byId('name').value.trim() || !draft.tokens.size || draft.tokens.size > 64 || !!draft.missing.length; });
  byId('search').addEventListener('input', function () { if (draft) renderChoices(); });
  byId('drop-missing').addEventListener('click', function () { if (draft) { draft.missing = []; render(); } });
  byId('use-worn').addEventListener('click', function () {
    if (draft) { draft.tokens = new Set(state.inventory.filter(function (p) { return p.worn && !p.blocked; }).map(function (p) { return p.token; })); render(); }
  });
  byId('save').addEventListener('click', function () { if (draft) send({ action: 'save', id: draft.id, name: byId('name').value.trim(), tokens: Array.from(draft.tokens) }); });
  byId('cancel').addEventListener('click', function () { draft = null; say(''); render(); });
  window.dovahhubRenderPlayerOutfits = function (active) {
    document.querySelector('.hearth-workspace--wardrobe').classList.toggle('is-player', active);
    byId('library').hidden = !active; byId('editor').hidden = !active; render();
  };
  window.dovahhubPlayerWardrobeActor = function () {
    return state.player.refId ? { id: '@player', player: true, name: state.player.name, refId: state.player.refId, loaded: state.player.loaded } : null;
  };
  window.dovahhubSetPlayerOutfits = function (data) {
    if (!data || !Array.isArray(data.inventory) || !Array.isArray(data.presets) || !data.player) return;
    if (state.epoch !== data.epoch) { draft = null; pending = false; armedDelete = 0; byId('capture-name').value = ''; say(''); }
    else if (draft && state.inventoryVersion !== data.inventoryVersion) { draft = null; say(DovahHubI18n.message("s_bfff52a35c3f")); }
    state = data;
    if (!state.available) say(data.message || (data.reason === 'lock' ? DovahHubI18n.message("s_d838ecc01bf3") : DovahHubI18n.message("s_dd87f9f15a07")), false);
    else if (state.inCombat) say(DovahHubI18n.message("s_f29c7b201116"), false);
    render(); if (window.dovahhubPlayerWardrobeUpdated) window.dovahhubPlayerWardrobeUpdated();
  };
  window.dovahhubPlayerOutfitsReset = function () {
    state = { available: false, epoch: 0, inventoryVersion: 0, inventory: [], presets: [], player: { name: DovahHubI18n.phrase('Player'), refId: 0, loaded: false } };
    draft = null; pending = false; armedDelete = 0;
  };
  window.dovahhubPlayerOutfitResult = function (result) {
    if (!result || result.epoch !== state.epoch) return;
    pending = false; if (result.ok) draft = null;
    say(result.message, result.ok); render();
  };
  render();
}());
