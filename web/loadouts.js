// DHUB-91/92: Wardrobe > Loadouts, what's in your hands. The list on the left (Equip, Edit, a key each, Save what
// I'm holding) and the editor in the middle (a part per hand, ammo, shout or power, an outfit to put on first, the
// keys and the Temporary switch). Native: hub/Loadouts.inc, through dovahhubLoadoutsGet and dovahhubLoadoutChange.
(function () {
  'use strict';
  const P = function (text, values) { return DovahHubI18n.phrase(text, values); };
  const byId = function (id) { return document.getElementById(id); };
  const SLOTS = ['right', 'left', 'ammo', 'voice'];
  const SLOT_NAMES = function () { return [P('Right hand'), P('Left hand'), P('Ammo'), P('Shout or power')]; };
  let state = { available: false, epoch: 0, choicesVersion: 0, loadouts: [], held: [], outfits: [], choices: { right: [], left: [], ammo: [], voice: [] }, cycleKey: null, last: 0, working: false };
  let active = false;
  let draft = null;     // { id, name, parts: [{ kind, token?, view }], outfit, temporary, key }
  let picking = -1;     // the part whose picker is open
  let search = '';
  let pending = false;
  let armedDelete = 0;
  let asked = false;
  let keyControl = null, cycleControl = null;

  function say(text, ok) {
    const status = byId('loadout-status');
    DovahHubI18n.setText(status, DovahHubI18n.result(text || ''));
    status.className = 'hearth-item-action-status' + (text ? ok === false ? ' is-warning' : ' is-ok' : '');
  }

  function ask() {
    if (typeof window.dovahhubLoadoutsGet === 'function') window.dovahhubLoadoutsGet('{}');
  }

  function send(request) {
    if (pending) return;
    if (typeof window.dovahhubLoadoutChange !== 'function') { say(P('Loadouts need the game running.'), false); return; }
    pending = true;
    window.dovahhubLoadoutChange(JSON.stringify(Object.assign({ epoch: state.epoch, choicesVersion: state.choicesVersion }, request)));
    render();
  }

  function button(label, onClick, extra) {
    const el = document.createElement('button');
    el.type = 'button';
    el.className = 'hearth-proof-button wf-wardrobe-small' + (extra ? ' ' + extra : '');
    DovahHubI18n.setText(el, label);
    el.addEventListener('click', onClick);
    return el;
  }

  function partText(view) {
    if (!view) return P('Leave as is');
    switch (view.kind) {
      case 'keep': return P('Leave as is');
      case 'empty': return P('Empty hand');
      case 'best': return P('Best available');
      default: return String(view.name || '');
    }
  }

  function partDetail(view, slot) {
    if (!view) return '';
    if (view.kind === 'keep') return slot === 0 || slot === 1 ? P("This loadout doesn't touch this hand.") : P("This loadout doesn't touch it.");
    if (view.kind === 'empty') return P('Nothing in this hand.');
    if (view.kind === 'best') return P('The best arrows or bolts you carry for the bow in hand.');
    if (view.present === false) return P('Not carried or not known: kept, and skipped when equipping.');
    if (view.bound) return P('Bound weapon: cast into this hand.');
    if (view.twoHanded) return P('Both hands.');
    return view.kind === 'spell' ? P('Spell') : view.kind === 'shout' ? P('Shout') : '';
  }

  function summary(loadout) {
    const names = loadout.parts.filter(function (p) { return p.kind !== 'keep'; }).map(function (p) { return String(partText(p)); });
    if (loadout.outfitName) names.push(loadout.outfitName);
    const missing = loadout.parts.filter(function (p) { return p.present === false; }).length;
    let text = names.join(' · ');
    if (loadout.temporary) text += ' · ' + P('puts back the last one when I sheathe');
    if (missing) text += ' · ' + P('{0} not carried', [missing]);
    return text;
  }

  function renderList() {
    const list = byId('loadout-list');
    list.replaceChildren();
    if (!state.loadouts.length) {
      const empty = document.createElement('p');
      empty.className = 'wf-wardrobe-empty';
      DovahHubI18n.setText(empty, P('No loadouts yet.'));
      list.appendChild(empty);
    }
    state.loadouts.forEach(function (loadout) {
      const row = document.createElement('div');
      row.className = 'wf-wardrobe-row wf-loadout-row' + (draft && draft.id === loadout.id ? ' is-worn' : '');
      const key = document.createElement('span');
      key.className = 'hearth-keycap';
      DovahHubI18n.setText(key, loadout.key && loadout.key.name ? loadout.key.name : '—');
      const label = document.createElement('div');
      label.className = 'wf-wardrobe-row-name';
      const name = document.createElement('b');
      DovahHubI18n.setText(name, loadout.name);
      const info = document.createElement('small');
      DovahHubI18n.setText(info, summary(loadout));
      if (loadout.parts.some(function (p) { return p.present === false; })) info.classList.add('is-missing');
      label.append(name, info);
      const buttons = document.createElement('div');
      buttons.className = 'wf-wardrobe-row-buttons';
      const busy = pending || state.working || !state.available;
      const equip = button(P('Equip'), function () { send({ action: 'equip', id: loadout.id }); });
      equip.disabled = busy;
      const edit = button(P('Edit'), function () { startEdit(loadout); });
      buttons.append(equip, edit);
      row.append(key, label, buttons);
      list.appendChild(row);
    });
    byId('loadout-capture').disabled = pending || !state.available;
  }

  function startEdit(loadout) {
    draft = {
      id: loadout.id, name: loadout.name, outfit: loadout.outfit || 0, temporary: !!loadout.temporary, key: loadout.key || null,
      parts: loadout.parts.map(function (view) { return { kind: 'same', view: view }; })
    };
    picking = -1; search = ''; armedDelete = 0;
    byId('loadout-name').value = loadout.name;
    say('');
    render();
  }

  function choose(slot, part) {
    draft.parts[slot] = part;
    picking = -1;
    search = '';
    render();
  }

  function renderPicker(host, slot) {
    const picker = document.createElement('div');
    picker.className = 'wf-loadout-picker';
    const searchLabel = document.createElement('label');
    searchLabel.className = 'hearth-search';
    const input = document.createElement('input');
    input.type = 'search';
    input.value = search;
    DovahHubI18n.setAttribute(input, 'placeholder', slot === 2 ? P('Search arrows and bolts…') : slot === 3 ? P('Search shouts and powers…') : P('Search weapons, spells, staves and torches…'));
    DovahHubI18n.setAttribute(input, 'aria-label', P('Search'));
    input.addEventListener('input', function () { search = input.value; renderPickerRows(rows, slot); });
    searchLabel.appendChild(input);
    const rows = document.createElement('div');
    rows.className = 'wf-loadout-picker-rows';
    picker.append(searchLabel, rows);
    host.appendChild(picker);
    renderPickerRows(rows, slot);
    setTimeout(function () {
      input.focus({ preventScroll: true });
      if (picker.scrollIntoView) picker.scrollIntoView({ block: 'nearest' });  // the panel scrolls to it; nothing is pushed off
    }, 0);
  }

  function renderPickerRows(rows, slot) {
    rows.replaceChildren();
    const add = function (name, detail, part) {
      const row = document.createElement('div');
      row.className = 'wf-wardrobe-item';
      const text = document.createElement('span');
      const b = document.createElement('b');
      DovahHubI18n.setText(b, name);
      const small = document.createElement('small');
      DovahHubI18n.setText(small, detail);
      text.append(b, small);
      row.append(text, button(P('Choose'), function () { choose(slot, part); }));
      rows.appendChild(row);
    };
    add(P('Leave as is'), slot < 2 ? P("This loadout doesn't touch this hand.") : P("This loadout doesn't touch it."), { kind: 'keep', view: { kind: 'keep' } });
    if (slot < 2) add(P('Empty hand'), P('Nothing in this hand.'), { kind: 'empty', view: { kind: 'empty' } });
    if (slot === 2) add(P('Best available'), P('The best arrows or bolts you carry for the bow in hand.'), { kind: 'best', view: { kind: 'best' } });
    const q = search.trim().toLowerCase();
    const kinds = { weapon: P('Weapon'), shield: P('Shield'), torch: P('Torch'), spell: P('Spell'), arrow: P('Arrows'), bolt: P('Bolts'), shout: P('Shout'), power: P('Power') };
    (state.choices[SLOTS[slot]] || []).filter(function (c) { return !q || String(c.name).toLowerCase().indexOf(q) >= 0; }).slice(0, 60).forEach(function (c) {
      add(c.name, kinds[c.kind] ? (c.twoHanded ? P('{0}, both hands', [kinds[c.kind]]) : kinds[c.kind]) : '', { kind: 'token', token: c.token, view: { kind: c.kind === 'shout' ? 'shout' : c.kind === 'spell' || c.kind === 'power' ? 'spell' : 'item', name: c.name, twoHanded: c.twoHanded, present: true } });
    });
  }

  function renderEditor() {
    const editing = !!draft;
    byId('loadout-empty').hidden = editing;
    byId('loadout-fields').hidden = !editing;
    if (!editing) return;
    const parts = byId('loadout-parts');
    parts.replaceChildren();
    const names = SLOT_NAMES();
    const twoHanded = draft.parts[0].view && draft.parts[0].view.twoHanded && draft.parts[0].view.kind !== 'keep';
    draft.parts.forEach(function (part, slot) {
      const row = document.createElement('div');
      const view = part.view;
      row.className = 'wf-loadout-part' + (view && view.present === false ? ' is-missing' : '') + (picking === slot ? ' is-open' : '');
      const label = document.createElement('span');
      label.className = 'wf-loadout-part__label';
      DovahHubI18n.setText(label, names[slot]);
      const item = document.createElement('span');
      item.className = 'wf-loadout-part__item';
      const b = document.createElement('b');
      const small = document.createElement('small');
      if (slot === 1 && twoHanded) {
        DovahHubI18n.setText(b, P('Taken by the right hand'));
        DovahHubI18n.setText(small, P('A bow or two-handed weapon holds both hands.'));
      } else {
        DovahHubI18n.setText(b, partText(view));
        DovahHubI18n.setText(small, partDetail(view, slot));
      }
      item.append(b, small);
      const change = button(picking === slot ? P('Close') : P('Change'), function () { picking = picking === slot ? -1 : slot; search = ''; render(); });
      change.disabled = slot === 1 && twoHanded;
      row.append(label, item, change);
      parts.appendChild(row);
      if (picking === slot) renderPicker(parts, slot);
    });
    // The outfit to put on first: one of Your outfits, or none.
    const outfitRow = document.createElement('div');
    outfitRow.className = 'wf-loadout-part';
    const outfitLabel = document.createElement('span');
    outfitLabel.className = 'wf-loadout-part__label';
    DovahHubI18n.setText(outfitLabel, P('Outfit'));
    const select = window.DovahHubChoices.create();
    select.classList.add('hearth-select');  // DHUB-180: keeps wf-choice-button
    DovahHubI18n.setAttribute(select, 'aria-label', P('Outfit'));
    const none = document.createElement('option');
    none.value = '0';
    DovahHubI18n.setText(none, P('No outfit change'));
    select.appendChild(none);
    (state.outfits || []).forEach(function (outfit) {
      const option = document.createElement('option');
      option.value = String(outfit.id);
      DovahHubI18n.setText(option, outfit.name);
      select.appendChild(option);
    });
    select.value = String(draft.outfit || 0);
    select.addEventListener('change', function () { draft.outfit = Number(select.value) || 0; });
    const outfitNote = document.createElement('small');
    outfitNote.className = 'wf-loadout-part__note';
    DovahHubI18n.setText(outfitNote, P('From Your outfits; put on first.'));
    outfitRow.append(outfitLabel, select, outfitNote);
    parts.appendChild(outfitRow);

    if (window.dovahhubBindingControl) {
      if (!keyControl) {
        keyControl = window.dovahhubBindingControl(String(P('Key')), { allow: 'keyboard' }, function (value) { if (draft) draft.key = value; });
        byId('loadout-key').replaceChildren(keyControl.el);
        cycleControl = window.dovahhubBindingControl(String(P('Next loadout')), { allow: 'keyboard' }, function (value) { send({ action: 'cycleKey', key: value }); });
        byId('loadout-cycle-key').replaceChildren(cycleControl.el);
      }
      keyControl.set(draft.key);
      cycleControl.set(state.cycleKey);
    }
    byId('loadout-temporary').checked = !!draft.temporary;
    const busy = pending || !state.available;
    byId('loadout-save').disabled = busy;
    byId('loadout-equip').disabled = busy || !draft.id || state.working;
    byId('loadout-delete').hidden = !draft.id;
    DovahHubI18n.setText(byId('loadout-delete'), armedDelete === draft.id ? P('Sure?') : P('Delete'));
  }

  function render() {
    if (!active) return;
    renderList();
    renderEditor();
  }

  byId('loadout-capture').addEventListener('click', function () {
    const name = byId('loadout-capture-name').value.trim();
    if (!name) { say(P('Name the loadout.'), false); byId('loadout-capture-name').focus(); return; }
    send({ action: 'capture', name: name });
  });
  byId('loadout-name').addEventListener('input', function () { if (draft) draft.name = byId('loadout-name').value; });
  byId('loadout-temporary').addEventListener('change', function () { if (draft) draft.temporary = byId('loadout-temporary').checked; });
  byId('loadout-save').addEventListener('click', function () {
    if (!draft) return;
    send({
      action: 'save', id: draft.id, name: draft.name, outfit: draft.outfit, temporary: draft.temporary, key: draft.key,
      parts: draft.parts.map(function (part) { return part.kind === 'token' ? { kind: 'token', token: part.token } : { kind: part.kind }; })
    });
  });
  byId('loadout-equip').addEventListener('click', function () { if (draft && draft.id) send({ action: 'equip', id: draft.id }); });
  byId('loadout-delete').addEventListener('click', function () {
    if (!draft || !draft.id) return;
    if (armedDelete !== draft.id) { armedDelete = draft.id; render(); return; }
    armedDelete = 0;
    send({ action: 'remove', id: draft.id });
    draft = null;
  });
  byId('loadout-cancel').addEventListener('click', function () { draft = null; picking = -1; say(''); render(); });

  window.dovahhubSetLoadouts = function (data) {
    if (!data || !Array.isArray(data.loadouts)) return;
    if (state.epoch !== data.epoch) { draft = null; picking = -1; pending = false; armedDelete = 0; }
    else if (draft && draft.parts.some(function (p) { return p.kind === 'token'; }) && state.choicesVersion !== data.choicesVersion) {
      // The tokens belong to the last list of what you carry: keep the draft's other choices, drop those.
      draft.parts = draft.parts.map(function (p) { return p.kind === 'token' ? { kind: 'same', view: (data.loadouts.find(function (l) { return l.id === draft.id; }) || { parts: [] }).parts[draft.parts.indexOf(p)] } : p; });
    }
    state = data;
    if (draft && draft.id) {
      const fresh = state.loadouts.find(function (l) { return l.id === draft.id; });
      if (!fresh) draft = null;
      else draft.parts.forEach(function (p, i) { if (p.kind === 'same') p.view = fresh.parts[i]; });
    }
    if (!state.available) say(P('Load a save, or wait a moment for the inventory to finish.'), false);
    render();
  };

  // DHUB-260: a save change clears the last save's loadouts, draft and pending change (the next save's list replaces them).
  window.dovahhubLoadoutsReset = function () {
    state = { available: false, epoch: 0, choicesVersion: 0, loadouts: [], held: [], outfits: [], choices: { right: [], left: [], ammo: [], voice: [] }, cycleKey: null, last: 0, working: false };
    draft = null; picking = -1; pending = false; armedDelete = 0; search = '';
    say('');
    if (active) render();
  };

  window.dovahhubLoadoutResult = function (result) {
    pending = false;
    if (!result) return;
    say(result.message, result.ok);
    if (result.ok && draft && draft.id === 0) draft = null;
    if (result.ok) byId('loadout-capture-name').value = '';
    render();
  };

  window.dovahhubRenderLoadouts = function (on) {
    active = on;
    byId('loadout-library').hidden = !on;
    byId('loadout-editor').hidden = !on;
    const workspace = document.querySelector('.hearth-workspace--wardrobe');
    if (workspace) workspace.classList.toggle('is-loadouts', on);
    if (on) { ask(); render(); }
  };
})();
