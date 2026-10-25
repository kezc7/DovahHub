/* Family is DovahHub metadata, not a marriage/adoption controller. */
(function () {
  'use strict';
  const byId = function (id) { return document.getElementById(id); };
  const route = document.querySelector('[data-route-panel="family"]');
  const tree = byId('family-tree');
  const details = byId('family-details');
  const editor = byId('family-editor');
  const message = byId('family-message');
  let snapshot = { available: false, epoch: 0, player: { name: 'Your character' }, members: [], providers: [] };
  let selected = 0, selectedParent = 0, draft = null, pending = false, selectNewest = false, removeArmed = 0;
  let searchTarget = 'actor', searchQuery = '';
  const labels = { spouse: 'Spouse', child: 'Child', biological: 'Biological child', adopted: 'Adoptive child',
    unspecified: 'Unspecified', baby: 'Baby', training: 'In training', adult: 'Adult' };
  function el(tag, className, text) {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (text !== undefined) node.textContent = text;
    return node;
  }
  function say(text) { message.textContent = text || ''; }
  function call(name, payload) {
    if (typeof window[name] !== 'function') { say('This action is available in Skyrim.'); return false; }
    window[name](JSON.stringify(payload || {})); return true;
  }
  function findMember(id) { return snapshot.members.find(function (m) { return m.id === id; }); }
  function portrait(member) {
    const box = el('div', 'wf-family-portrait', (member.name || '?').charAt(0));
    if (typeof member.portrait === 'string' && member.portrait.startsWith('portraits/')) {
      const img = el('img'); img.alt = ''; img.src = member.portrait; img.loading = 'lazy';
      img.addEventListener('error', function () { img.remove(); }); box.appendChild(img);
    }
    return box;
  }
  function card(member) {
    const button = el('button', 'wf-family-card' + (!selectedParent && selected === member.id ? ' is-selected' : ''));
    button.type = 'button'; button.dataset.meridianId = 'family-' + member.id;
    button.append(portrait(member), el('strong', '', member.name), el('small', '', member.role === 'spouse' ? 'Spouse' : labels[member.stage] || 'Child'));
    if (member.actorInfo && member.actorInfo.dead) button.appendChild(el('small', 'is-muted', 'Deceased'));
    else if (member.actorInfo && member.actorInfo.disabled) button.appendChild(el('small', 'is-muted', 'Currently disabled'));
    button.addEventListener('click', function () {
      if (pending) return;
      selected = member.id; selectedParent = 0; draft = null; removeArmed = 0; render();
    });
    return button;
  }
  function button(label, action) {
    const node = el('button', 'hearth-proof-button', label); node.type = 'button';
    node.addEventListener('click', action); return node;
  }
  function fact(list, label, value) {
    const row = el('div'); row.append(el('dt', '', label), el('dd', '', value || 'Unspecified')); list.appendChild(row);
  }
  function parentFor(actor) {
    const child = snapshot.members.find(function (m) { return m.role === 'child' && m.otherParent === actor; });
    if (!child) return null;
    const spouse = snapshot.members.find(function (m) { return m.role === 'spouse' && m.actor === actor; });
    return { actor: actor, name: spouse ? spouse.name : child.otherParentName || 'Unavailable parent',
      portrait: child.otherParentPortrait || spouse && spouse.portrait, portraitKey: child.otherParentPortraitKey,
      actorInfo: child.otherParentInfo || spouse && spouse.actorInfo, spouse: spouse };
  }
  function parentCard(parent) {
    const node = button('', function () {
      if (pending) return;
      selectedParent = parent.actor; draft = null; removeArmed = 0; render();
    });
    node.className = 'wf-family-card wf-family-parent' + (selectedParent === parent.actor ? ' is-selected' : '');
    node.dataset.meridianId = 'family-parent-' + parent.actor;
    node.setAttribute('aria-label', parent.name + ', Other parent');
    node.append(portrait(parent), el('strong', '', parent.name), el('small', '', parent.spouse ? 'Spouse · Other parent' : 'Other parent'));
    return node;
  }
  function renderParentDetails(parent) {
    details.append(el('div', 'hearth-detail-kicker', parent.spouse ? 'Spouse and parent' : 'Other parent'), portrait(parent), el('h2', '', parent.name));
    const facts = el('dl', 'hearth-facts');
    const children = snapshot.members.filter(function (m) { return m.role === 'child' && m.otherParent === parent.actor; });
    fact(facts, 'Children together', String(children.length));
    fact(facts, 'Location', parent.actorInfo ? parent.actorInfo.location || 'Unknown location' : 'NPC reference unavailable');
    fact(facts, 'Status', parent.actorInfo ? parent.actorInfo.dead ? 'Deceased' : parent.actorInfo.disabled ? 'Currently disabled' : 'Alive' : 'Unavailable');
    details.appendChild(facts);
    const actions = el('div', 'wf-family-actions');
    const person = typeof latestPeople !== 'undefined' ? latestPeople.find(function (p) { return p.refId === parent.actor; }) : null;
    if (person && typeof openRelationshipOnPeople === 'function') actions.appendChild(button('Open in People', function () { openRelationshipOnPeople(person.id); }));
    if (parent.portraitKey) actions.appendChild(button('Set portrait', function () { call('dovahhubSetPortrait', { id: parent.portraitKey }); }));
    if (parent.spouse) {
      actions.appendChild(button('Edit family member', function () { selectedParent = 0; selected = parent.spouse.id; begin(parent.spouse); }));
      actions.appendChild(button(removeArmed === parent.spouse.id ? 'Confirm removal' : 'Remove from tree', function () {
        if (removeArmed !== parent.spouse.id) { removeArmed = parent.spouse.id; renderDetails(); return; }
        sendChange(Object.assign({}, parent.spouse, { action: 'remove' }));
      }));
    }
    details.appendChild(actions);
    details.appendChild(el('div', 'hearth-detail-kicker', 'Children together'));
    children.forEach(function (child) {
      details.appendChild(button(child.name, function () { if (pending) return; selectedParent = 0; selected = child.id; render(); }));
    });
  }
  function renderDetails() {
    details.replaceChildren(); details.hidden = !!draft; editor.hidden = !draft;
    if (draft) return;
    if (selectedParent) {
      const parent = parentFor(selectedParent);
      if (parent) { renderParentDetails(parent); return; }
    }
    const member = findMember(selected);
    if (!member) { details.append(el('div', 'hearth-detail-kicker', 'Your family'), el('h2', '', 'Select a family member'), el('p', 'hearth-detail-note hearth-detail-note--top', 'Add a spouse or child, or select a card to see their details.')); return; }
    details.append(el('div', 'hearth-detail-kicker', labels[member.role]), portrait(member), el('h2', '', member.name));
    const facts = el('dl', 'hearth-facts');
    if (member.role === 'child') {
      fact(facts, 'Parentage', labels[member.parentage] || 'Not recorded'); fact(facts, 'Life stage', labels[member.stage]);
      fact(facts, 'Other parent', member.otherParentName);
      fact(facts, 'Adopted into household', member.parentage === 'adopted' || member.adopted ? 'Yes' :
        member.parentage === 'biological' ? 'No' : 'Not recorded');
    }
    fact(facts, 'Source', member.source);
    fact(facts, 'Location', member.actorInfo ? member.actorInfo.location || 'Unknown location' : 'No NPC assigned');
    fact(facts, 'Status', member.actorInfo ? member.actorInfo.dead ? 'Deceased' : member.actorInfo.disabled ? 'Currently disabled' : 'Alive' : 'Record only; actor unavailable or not assigned');
    details.appendChild(facts);
    const actions = el('div', 'wf-family-actions');
    actions.append(button('Edit family member', function () { begin(member); }), button(removeArmed === member.id ? 'Confirm removal' : 'Remove from tree', function () {
      if (removeArmed !== member.id) { removeArmed = member.id; renderDetails(); return; }
      sendChange(Object.assign({}, member, { action: 'remove' }));
    }));
    const person = typeof latestPeople !== 'undefined' ? latestPeople.find(function (p) { return p.refId === member.actor; }) : null;
    if (person && typeof openRelationshipOnPeople === 'function') actions.appendChild(button('Open in People', function () { openRelationshipOnPeople(person.id); }));
    details.appendChild(actions);
  }
  function render(refreshPlayer) {
    const focused = document.activeElement && document.activeElement.dataset.meridianId;
    tree.replaceChildren();
    byId('family-add').disabled = !snapshot.available || pending;
    byId('family-count').textContent = snapshot.available
      ? snapshot.members.filter(function (m) { return m.role === 'spouse'; }).length + ' spouses · ' + snapshot.members.filter(function (m) { return m.role === 'child'; }).length + ' children'
      : 'Load a save to see your family.';
    if (snapshot.available) {
      const canvas = el('div', 'wf-family-canvas');
      const couple = el('section', 'wf-family-couple'); couple.setAttribute('aria-label', 'Your character');
      const player = button('', function () { document.querySelector('[data-route="character"]').click(); });
      player.classList.add('wf-family-card', 'wf-family-player');
      player.dataset.meridianId = 'family-player';
      player.append(portrait(snapshot.player), el('strong', '', snapshot.player.name), el('small', '', 'You'));
      const playerFace = player.querySelector('.wf-family-portrait');
      playerFace.id = 'family-player-portrait';
      playerFace.replaceChildren(el('span', '', (snapshot.player.name || '?').charAt(0)));
      couple.appendChild(player);
      canvas.appendChild(couple);
      const children = snapshot.members.filter(function (m) { return m.role === 'child'; });
      const groups = new Map();
      children.forEach(function (m) { const key = m.otherParent || 0; if (!groups.has(key)) groups.set(key, []); groups.get(key).push(m); });
      const branches = el('div', 'wf-family-branches');
      groups.forEach(function (members, parent) {
        const branch = el('section', 'wf-family-branch');
        branch.dataset.parent = String(parent);
        branch.setAttribute('aria-label', parent ? 'Children with ' + (members[0].otherParentName || 'Unspecified parent') : 'Children with other parent unspecified');
        const parents = el('div', 'wf-family-parent-row');
        if (parent) {
          parents.appendChild(parentCard(parentFor(parent)));
        } else {
          // A label, not an invented person or an inferred spouse.
          branch.classList.add('wf-family-unknown-branch');
          parents.appendChild(el('div', 'wf-family-unknown', 'Other parent unspecified'));
        }
        branch.appendChild(parents);
        const row = el('div', 'wf-family-children');
        members.forEach(function (m) { const child = el('div', 'wf-family-child'); child.appendChild(card(m)); row.appendChild(child); });
        branch.appendChild(row); branches.appendChild(branch);
      });
      snapshot.members.filter(function (m) { return m.role === 'spouse' && (!m.actor || !groups.has(m.actor)); }).forEach(function (m) {
        const branch = el('section', 'wf-family-branch wf-family-spouse-branch');
        branch.setAttribute('aria-label', m.name + ', spouse; no children recorded together');
        const parents = el('div', 'wf-family-parent-row'); parents.appendChild(card(m)); branch.appendChild(parents);
        branches.appendChild(branch);
      });
      couple.classList.toggle('has-branches', branches.childElementCount > 0);
      canvas.appendChild(branches); tree.appendChild(canvas);
      if (!children.length) tree.appendChild(el('p', 'wf-family-empty', 'No children recorded yet. Add a child or refresh to read supported family data.'));
    } else tree.appendChild(el('p', 'wf-family-empty', 'Your family tree is kept separately for each saved character.'));
    byId('family-sources').replaceChildren();
    snapshot.providers.forEach(function (p) { const paragraph = el('p'); paragraph.append(el('strong', '', p.name + ': '), document.createTextNode(p.status)); byId('family-sources').appendChild(paragraph); });
    renderDetails();
    if (window.dovahhubShowFamilyPlayer) window.dovahhubShowFamilyPlayer(snapshot.available ? snapshot.player : null, snapshot.epoch, !!refreshPlayer);
    if (focused) {
      const next = Array.from(tree.querySelectorAll('[data-meridian-id]')).find(function (node) { return node.dataset.meridianId === focused; });
      if (next) next.focus({ preventScroll: true });
    }
  }
  function fillParents() {
    const select = byId('family-parent'); select.replaceChildren();
    const options = new Map([[0, 'Unspecified']]);
    snapshot.members.filter(function (m) { return m.role === 'spouse' && m.actor && m.actor !== draft.actor; }).forEach(function (m) { options.set(m.actor, m.name); });
    if (draft.otherParent) options.set(draft.otherParent, draft.otherParentName || 'Assigned NPC');
    options.forEach(function (name, id) { const option = el('option', '', name); option.value = String(id); select.appendChild(option); });
    select.value = String(draft.otherParent || 0);
  }
  function begin(member) {
    if (!snapshot.available || pending) return;
    selectedParent = 0;
    draft = Object.assign({ id: 0, actor: 0, otherParent: 0, name: '', role: 'child', parentage: 'unspecified', stage: 'unspecified', adopted: false }, member || {});
    byId('family-editor-title').textContent = draft.id ? 'Edit family member' : 'Add family member';
    byId('family-name').value = draft.name; byId('family-role').value = draft.role;
    byId('family-parentage').value = draft.parentage; byId('family-stage').value = draft.stage;
    byId('family-adopted').checked = draft.adopted;
    byId('family-actor-label').textContent = draft.actor ? 'NPC reference 0x' + draft.actor.toString(16).toUpperCase() : 'No NPC assigned (record only)';
    byId('family-unlink').disabled = !draft.actor;
    byId('family-merge-label').hidden = true; byId('family-merge').checked = false; draft.mergeId = 0;
    byId('family-child-fields').hidden = draft.role !== 'child';
    byId('family-search-panel').hidden = true; searchQuery = ''; byId('family-search').value = '';
    fillParents(); renderDetails(); byId('family-name').focus();
  }
  function sendChange(data) {
    if (pending) return;
    selectNewest = !data.id && data.action === 'save';
    pending = true; byId('family-save').disabled = true; byId('family-add').disabled = true;
    say('Saving family record…');
    if (!call('dovahhubFamilyChange', Object.assign({}, data, { epoch: snapshot.epoch }))) { pending = false; byId('family-save').disabled = false; render(); }
  }
  editor.addEventListener('submit', function (event) {
    event.preventDefault(); if (!draft || pending) return;
    const role = byId('family-role').value;
    sendChange(Object.assign({}, draft, { action: 'save', name: byId('family-name').value.trim(), role: role,
      parentage: role === 'child' ? byId('family-parentage').value : 'unspecified', stage: role === 'child' ? byId('family-stage').value : 'adult',
      mergeId: byId('family-merge').checked ? draft.mergeId || 0 : 0,
      otherParent: role === 'child' ? Number(byId('family-parent').value) : 0, adopted: role === 'child' && byId('family-adopted').checked }));
  });
  byId('family-role').addEventListener('change', function () { byId('family-child-fields').hidden = this.value !== 'child'; });
  byId('family-cancel').addEventListener('click', function () { if (pending) return; draft = null; searchQuery = ''; say(''); renderDetails(); });
  byId('family-add').addEventListener('click', function () { begin(null); });
  byId('family-unlink').addEventListener('click', function () { if (!draft) return; draft.actor = 0; draft.mergeId = 0; byId('family-merge-label').hidden = true; byId('family-merge').checked = false; byId('family-actor-label').textContent = 'No NPC assigned (record only)'; this.disabled = true; });
  function showSearch(target) {
    if (!draft || pending) return;
    searchTarget = target; searchQuery = ''; byId('family-search').value = '';
    byId('family-search-panel').hidden = false; byId('family-search-results').replaceChildren();
    byId('family-search-status').textContent = target === 'parent' ? 'Select the other parent. This does not imply marriage.' : 'Choose the exact NPC; locations and reference IDs distinguish copies.';
    byId('family-search').focus();
  }
  byId('family-find-actor').addEventListener('click', function () { showSearch('actor'); });
  byId('family-find-parent').addEventListener('click', function () { showSearch('parent'); });
  function search() {
    if (!draft || pending) return;
    searchQuery = byId('family-search').value.trim();
    byId('family-search-results').replaceChildren();
    if (searchQuery.length < 2) { byId('family-search-status').textContent = 'Enter at least two characters.'; return; }
    byId('family-search-status').textContent = 'Searching…'; call('dovahhubFamilySearch', { query: searchQuery });
  }
  byId('family-search-go').addEventListener('click', search);
  byId('family-search').addEventListener('keydown', function (event) { if (event.key === 'Enter') { event.preventDefault(); search(); } });
  window.dovahhubFamilyCandidates = function (data) {
    if (!draft || !data || data.epoch !== snapshot.epoch || data.query !== searchQuery) return;
    const results = byId('family-search-results'); results.replaceChildren();
    const candidates = Array.isArray(data.candidates) ? data.candidates : [];
    byId('family-search-status').textContent = data.more ? 'First 60 matches. Refine the name to see more.' : candidates.length + ' matches';
    candidates.forEach(function (candidate) {
      const item = button('', function () {
        if (!draft || pending) return;
        if (searchTarget === 'parent') { draft.otherParent = candidate.actor; draft.otherParentName = candidate.name; fillParents(); }
        else {
          draft.actor = candidate.actor; byId('family-actor-label').textContent = candidate.name + ' · 0x' + candidate.actor.toString(16).toUpperCase(); byId('family-unlink').disabled = false;
          if (!byId('family-name').value.trim()) byId('family-name').value = candidate.name;
          const other = snapshot.members.find(function (m) { return m.actor === candidate.actor && m.id !== draft.id; });
          draft.mergeId = draft.id && other ? other.id : 0; byId('family-merge').checked = false;
          byId('family-merge-label').hidden = !draft.mergeId;
          byId('family-merge-text').textContent = other ? 'Merge with “' + other.name + '” when saving (one family record)' : '';
        }
        byId('family-search-panel').hidden = true;
      });
      item.append(el('strong', '', candidate.name), el('small', '', (candidate.location || candidate.race || 'Unknown location') + ' · 0x' + candidate.actor.toString(16).toUpperCase()));
      results.appendChild(item);
    });
  };
  window.dovahhubSetFamily = function (data) {
    const nextEpoch = data && Number.isSafeInteger(data.epoch) ? data.epoch : 0;
    if (nextEpoch !== snapshot.epoch) { draft = null; pending = false; selected = 0; selectedParent = 0; removeArmed = 0; selectNewest = false; searchQuery = ''; byId('family-save').disabled = false; say(''); }
    snapshot = { available: !!data && data.available === true, epoch: nextEpoch, player: data && data.player || { name: 'Your character' },
      members: data && Array.isArray(data.members) ? data.members.filter(function (m) { return m && Number.isInteger(m.id) && typeof m.name === 'string' && (m.role === 'child' || m.role === 'spouse'); }) : [],
      providers: data && Array.isArray(data.providers) ? data.providers : [] };
    if (!snapshot.available) { draft = null; pending = false; selected = 0; selectedParent = 0; selectNewest = false; byId('family-save').disabled = false; }
    if (selectedParent && !parentFor(selectedParent)) selectedParent = 0;
    if (selectNewest && snapshot.members.length) { selected = Math.max.apply(null, snapshot.members.map(function (m) { return m.id; })); selectNewest = false; }
    if (!findMember(selected)) selected = snapshot.members.length ? snapshot.members[0].id : 0;
    render(true);
  };
  window.dovahhubFamilyReset = function () {
    snapshot = { available: false, epoch: 0, player: { name: 'Your character' }, members: [], providers: [] };
    draft = null; pending = false; selected = 0; selectedParent = 0; removeArmed = 0; searchQuery = '';
  };
  window.dovahhubFamilyResult = function (data) {
    if (!data || data.epoch !== snapshot.epoch) return;
    pending = false; byId('family-save').disabled = false;
    byId('family-add').disabled = !snapshot.available;
    if (data && data.ok) { draft = null; removeArmed = 0; }
    else selectNewest = false;
    say(data && data.message || 'The family change could not be saved.'); renderDetails();
  };
  window.dovahhubFamilyEnter = function () { call('dovahhubFamilyGet'); };
  byId('family-refresh').addEventListener('click', function () { if (draft) { say('Save or cancel your edit before refreshing.'); return; } window.dovahhubFamilyEnter(); });
  render();
})();
