/* Family is DovahHub metadata, not a marriage/adoption controller. */
(function () {
  'use strict';
  const byId = function (id) { return document.getElementById(id); };
  const route = document.querySelector('[data-route-panel="family"]');
  const tree = byId('family-tree');
  const details = byId('family-details');
  const editor = byId('family-editor');
  const message = byId('family-message');
  const P = DovahHubI18n.phrase, N = DovahHubI18n.native;
  let snapshot = { available: false, epoch: 0, player: { name: P('Your character') }, members: [], providers: [] };
  let selected = 0, selectedParent = 0, draft = null, pending = false, selectNewest = false, removeArmed = 0;
  let searchTarget = 'actor', searchQuery = '';
  const labels = { spouse: DovahHubI18n.message("s_04aee080b498"), child: DovahHubI18n.message("s_6842c74c4d51"), biological: DovahHubI18n.message("s_d23798b7b35e"), adopted: DovahHubI18n.message("s_0cc9378055c4"),
    unspecified: DovahHubI18n.message("s_a6e7eb706e11"), baby: DovahHubI18n.message("s_13c3d98d3a24"), training: DovahHubI18n.message("s_e306e7bfaf54"), adult: DovahHubI18n.message("s_17748728d42a") };
  function el(tag, className, text) {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (text !== undefined) DovahHubI18n.setText(node, text);
    return node;
  }
  function say(text) { DovahHubI18n.setText(message, ((text || ''))); }
  function call(name, payload) {
    if (typeof window[name] !== 'function') { say(DovahHubI18n.message("s_838121f93638")); return false; }
    window[name](JSON.stringify(payload || {})); return true;
  }
  function findMember(id) { return snapshot.members.find(function (m) { return m.id === id; }); }
  function portrait(member) {
    const box = el('div', 'wf-family-portrait', (member.name || '?').charAt(0));
    if (typeof member.portrait === 'string' && member.portrait.startsWith('portraits/') && window.DovahHubPictures) {
      // DHUB-239: DovahHub's pictures aren't in the page folder; native sends each one.
      const img = el('img'); img.alt = ''; box.appendChild(img);
      img.addEventListener('error', function () { img.remove(); });
      window.DovahHubPictures.show(img, member.portrait, function () { img.remove(); });
    }
    return box;
  }
  // DHUB-83: DovahHeraldry's arms for a spouse or child, asked for as the player's and the companion's are. Without
  // DovahHeraldry, or without arms for them, the image stays hidden. heraldry.js asks again on open and on
  // kMsgArmsChanged.
  function memberArms(node, actor) {
    const image = el('img', 'wf-coat-of-arms wf-coat-of-arms--member');
    image.alt = ''; image.hidden = true; node.appendChild(image);
    if (window.dovahhubShowArms) window.dovahhubShowArms(image, actor);
  }
  function card(member) {
    const button = el('button', 'wf-family-card' + (!selectedParent && selected === member.id ? ' is-selected' : ''));
    button.type = 'button'; button.dataset.meridianId = 'family-' + member.id;
    button.append(portrait(member), el('strong', '', member.name), el('small', '', member.role === 'spouse' ? DovahHubI18n.message("s_04aee080b498") : (labels[member.stage] || DovahHubI18n.message("s_6842c74c4d51"))));
    if (member.actorInfo && member.actorInfo.dead) button.appendChild(el('small', 'is-muted', DovahHubI18n.message("s_f13fa3438318")));
    else if (member.actorInfo && member.actorInfo.disabled) button.appendChild(el('small', 'is-muted', DovahHubI18n.message("s_5259016382b8")));
    memberArms(button, member.actor);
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
    const row = el('div'); row.append(el('dt', '', label), el('dd', '', (value || DovahHubI18n.message("s_a6e7eb706e11")))); list.appendChild(row);
  }
  function parentFor(actor) {
    const child = snapshot.members.find(function (m) { return m.role === 'child' && m.otherParent === actor; });
    if (!child) return null;
    const spouse = snapshot.members.find(function (m) { return m.role === 'spouse' && m.actor === actor; });
    return { actor: actor, name: spouse ? spouse.name : N(child.otherParentName) || P('Unavailable parent'),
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
    DovahHubI18n.setAttribute(node, 'aria-label', DovahHubI18n.message("s_83eb9745dd31", [parent.name]));
    node.append(portrait(parent), el('strong', '', parent.name), el('small', '', parent.spouse ? DovahHubI18n.message("s_a52655f6c0be") : DovahHubI18n.message("s_985c04dd9d9f")));
    if (parent.spouse) memberArms(node, parent.actor);
    return node;
  }
  // Other mods' rows for the person shown (DovahHub_API.h AddSection "family"), such as DovahHeraldry's arms.
  function moduleSections(actor, role) {
    if (!actor) return;
    const host = el('div', 'wf-module-sections'); host.dataset.moduleSections = 'family'; host.hidden = true;
    details.appendChild(host);
    if (window.dovahhubModuleSectionsFor) window.dovahhubModuleSectionsFor('family', { refId: actor, role: role });
  }
  function renderParentDetails(parent) {
    details.append(el('div', 'hearth-detail-kicker', parent.spouse ? DovahHubI18n.message("s_de3613d100a7") : DovahHubI18n.message("s_985c04dd9d9f")), portrait(parent), el('h2', '', parent.name));
    const facts = el('dl', 'hearth-facts');
    const children = snapshot.members.filter(function (m) { return m.role === 'child' && m.otherParent === parent.actor; });
    fact(facts, DovahHubI18n.message("s_16e897075930"), String(children.length));
    fact(facts, DovahHubI18n.message("s_d219c68101f5"), parent.actorInfo ? (parent.actorInfo.location || DovahHubI18n.message("s_4f20e4f5bc3d")) : DovahHubI18n.message("s_df5fb3831cc2"));
    fact(facts, DovahHubI18n.message("s_bae7d5be7082"), parent.actorInfo ? parent.actorInfo.dead ? DovahHubI18n.message("s_f13fa3438318") : parent.actorInfo.disabled ? DovahHubI18n.message("s_5259016382b8") : DovahHubI18n.message("s_cf8a16921699") : DovahHubI18n.message("s_2c9c1f79142d"));
    details.appendChild(facts);
    const actions = el('div', 'wf-family-actions');
    const person = typeof latestPeople !== 'undefined' ? latestPeople.find(function (p) { return p.refId === parent.actor; }) : null;
    if (person && typeof openRelationshipOnPeople === 'function') actions.appendChild(button(DovahHubI18n.message("s_fedf3915986d"), function () { openRelationshipOnPeople(person.id); }));
    if (parent.portraitKey) actions.appendChild(button(DovahHubI18n.message("s_b311e5cc7c03"), function () { call('dovahhubSetPortrait', { id: parent.portraitKey }); }));
    if (parent.spouse) {
      actions.appendChild(button(DovahHubI18n.message("s_4919765b8322"), function () { selectedParent = 0; selected = parent.spouse.id; begin(parent.spouse); }));
      actions.appendChild(button(removeArmed === parent.spouse.id ? DovahHubI18n.message("s_9b83f708e285") : DovahHubI18n.message("s_f125d769ce64"), function () {
        if (removeArmed !== parent.spouse.id) { removeArmed = parent.spouse.id; renderDetails(); return; }
        sendChange(Object.assign({}, parent.spouse, { action: 'remove' }));
      }));
    }
    details.appendChild(actions);
    moduleSections(parent.actor, parent.spouse ? 'spouse' : 'parent');
    details.appendChild(el('div', 'hearth-detail-kicker', DovahHubI18n.message("s_16e897075930")));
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
    if (!member) { details.append(el('div', 'hearth-detail-kicker', DovahHubI18n.message("s_928655b7f04c")), el('h2', '', DovahHubI18n.message("s_8ad3fbcd0e83")), el('p', 'hearth-detail-note hearth-detail-note--top', DovahHubI18n.message("s_24c197fcf309"))); return; }
    details.append(el('div', 'hearth-detail-kicker', labels[member.role]), portrait(member), el('h2', '', member.name));
    const facts = el('dl', 'hearth-facts');
    if (member.role === 'child') {
      fact(facts, DovahHubI18n.message("s_b78891162cef"), (labels[member.parentage] || DovahHubI18n.message("s_305cc3649e63"))); fact(facts, DovahHubI18n.message("s_07da38b9e374"), labels[member.stage]);
      fact(facts, DovahHubI18n.message("s_985c04dd9d9f"), member.otherParentName);
      fact(facts, DovahHubI18n.message("s_5c115bdda579"), member.parentage === 'adopted' || member.adopted ? DovahHubI18n.message("s_5397e0583f14") : member.parentage === 'biological' ? DovahHubI18n.message("s_816c52fd2bdd") : DovahHubI18n.message("s_305cc3649e63"));
    }
    fact(facts, DovahHubI18n.message("s_6da13addb000"), N(member.source));
    fact(facts, DovahHubI18n.message("s_d219c68101f5"), member.actorInfo ? (member.actorInfo.location || DovahHubI18n.message("s_4f20e4f5bc3d")) : DovahHubI18n.message("s_2ae989bb0337"));
    fact(facts, DovahHubI18n.message("s_bae7d5be7082"), member.actorInfo ? member.actorInfo.dead ? DovahHubI18n.message("s_f13fa3438318") : member.actorInfo.disabled ? DovahHubI18n.message("s_5259016382b8") : DovahHubI18n.message("s_cf8a16921699") : DovahHubI18n.message("s_72bb1f7395a3"));
    details.appendChild(facts);
    const actions = el('div', 'wf-family-actions');
    actions.append(button(DovahHubI18n.message("s_4919765b8322"), function () { begin(member); }), button(removeArmed === member.id ? DovahHubI18n.message("s_9b83f708e285") : DovahHubI18n.message("s_f125d769ce64"), function () {
      if (removeArmed !== member.id) { removeArmed = member.id; renderDetails(); return; }
      sendChange(Object.assign({}, member, { action: 'remove' }));
    }));
    const person = typeof latestPeople !== 'undefined' ? latestPeople.find(function (p) { return p.refId === member.actor; }) : null;
    if (person && typeof openRelationshipOnPeople === 'function') actions.appendChild(button(DovahHubI18n.message("s_fedf3915986d"), function () { openRelationshipOnPeople(person.id); }));
    details.appendChild(actions);
    moduleSections(member.actor, member.role);
  }
  function render(refreshPlayer) {
    const focused = document.activeElement && document.activeElement.dataset.meridianId;
    tree.replaceChildren();
    byId('family-add').disabled = !snapshot.available || pending;
    // "1 spouse · 2 children": each count in its own singular or plural, by the language's plural rule.
    const spouses = snapshot.members.filter(function (m) { return m.role === 'spouse'; }).length;
    const children = snapshot.members.filter(function (m) { return m.role === 'child'; }).length;
    DovahHubI18n.setText(byId('family-count'), (snapshot.available ? DovahHubI18n.join([DovahHubI18n.count(spouses, "s_2361a641689c", "s_316dae5febe4"), ' · ',
      DovahHubI18n.count(children, "s_c24d09359ec5", "s_8d4ecb112927")]) : DovahHubI18n.message("s_99ac244adf21")));
    if (snapshot.available) {
      const canvas = el('div', 'wf-family-canvas');
      const couple = el('section', 'wf-family-couple'); DovahHubI18n.setAttribute(couple, 'aria-label', DovahHubI18n.message("s_ba1c4c9750b8"));
      const player = button('', function () { document.querySelector('[data-route="character"]').click(); });
      player.classList.add('wf-family-card', 'wf-family-player');
      player.dataset.meridianId = 'family-player';
      player.append(portrait(snapshot.player), el('strong', '', snapshot.player.name), el('small', '', DovahHubI18n.message("s_905cb326c779")));
      const playerFace = player.querySelector('.wf-family-portrait');
      playerFace.id = 'family-player-portrait';
      playerFace.replaceChildren(el('span', '', (snapshot.player.name || '?').charAt(0)));
      const arms = el('img', 'wf-coat-of-arms wf-coat-of-arms--family');
      arms.alt = ''; arms.hidden = true; player.appendChild(arms);
      // Married: the couple's arms, as DovahHeraldry impales them; otherwise the player's own.
      if (window.dovahhubShowArms) window.dovahhubShowArms(arms, 'player', 'impaled');
      couple.appendChild(player);
      canvas.appendChild(couple);
      const children = snapshot.members.filter(function (m) { return m.role === 'child'; });
      const groups = new Map();
      children.forEach(function (m) { const key = m.otherParent || 0; if (!groups.has(key)) groups.set(key, []); groups.get(key).push(m); });
      const branches = el('div', 'wf-family-branches');
      groups.forEach(function (members, parent) {
        const branch = el('section', 'wf-family-branch');
        branch.dataset.parent = String(parent);
        DovahHubI18n.setAttribute(branch, 'aria-label', parent ? DovahHubI18n.message("s_edd44b9ea9e9", [(members[0].otherParentName || DovahHubI18n.message("s_9f1dc7a263b7"))]) : DovahHubI18n.message("s_459b7d0ca045"));
        const parents = el('div', 'wf-family-parent-row');
        if (parent) {
          parents.appendChild(parentCard(parentFor(parent)));
        } else {
          // A label, not an invented person or an inferred spouse.
          branch.classList.add('wf-family-unknown-branch');
          parents.appendChild(el('div', 'wf-family-unknown', DovahHubI18n.message("s_bd004cc5842d")));
        }
        branch.appendChild(parents);
        const row = el('div', 'wf-family-children');
        members.forEach(function (m) { const child = el('div', 'wf-family-child'); child.appendChild(card(m)); row.appendChild(child); });
        branch.appendChild(row); branches.appendChild(branch);
      });
      snapshot.members.filter(function (m) { return m.role === 'spouse' && (!m.actor || !groups.has(m.actor)); }).forEach(function (m) {
        const branch = el('section', 'wf-family-branch wf-family-spouse-branch');
        DovahHubI18n.setAttribute(branch, 'aria-label', DovahHubI18n.message("s_69b6fd3b6ade", [m.name]));
        const parents = el('div', 'wf-family-parent-row'); parents.appendChild(card(m)); branch.appendChild(parents);
        branches.appendChild(branch);
      });
      couple.classList.toggle('has-branches', branches.childElementCount > 0);
      canvas.appendChild(branches); tree.appendChild(canvas);
      if (!children.length) tree.appendChild(el('p', 'wf-family-empty', DovahHubI18n.message("s_ed695b2269c7")));
    } else tree.appendChild(el('p', 'wf-family-empty', DovahHubI18n.message("s_630d4fb7fd27")));
    byId('family-sources').replaceChildren();
    snapshot.providers.forEach(function (p) { const paragraph = el('p'); paragraph.append(el('strong', '', DovahHubI18n.join([N(p.name), ': '])), DovahHubI18n.textNode(N(p.status))); byId('family-sources').appendChild(paragraph); });
    renderDetails();
    if (window.dovahhubShowFamilyPlayer) window.dovahhubShowFamilyPlayer(snapshot.available ? snapshot.player : null, snapshot.epoch, !!refreshPlayer);
    if (focused) {
      const next = Array.from(tree.querySelectorAll('[data-meridian-id]')).find(function (node) { return node.dataset.meridianId === focused; });
      if (next) next.focus({ preventScroll: true });
    }
  }
  function fillParents() {
    const select = byId('family-parent'); select.replaceChildren();
    const options = new Map([[0, P('Unspecified')]]);
    snapshot.members.filter(function (m) { return m.role === 'spouse' && m.actor && m.actor !== draft.actor; }).forEach(function (m) { options.set(m.actor, m.name); });
    if (draft.otherParent) options.set(draft.otherParent, N(draft.otherParentName) || P('Assigned NPC'));
    options.forEach(function (name, id) { const option = el('option', '', name); option.value = String(id); select.appendChild(option); });
    select.value = String(draft.otherParent || 0);
  }
  function begin(member) {
    if (!snapshot.available || pending) return;
    selectedParent = 0;
    draft = Object.assign({ id: 0, actor: 0, otherParent: 0, name: '', role: 'child', parentage: 'unspecified', stage: 'unspecified', adopted: false }, member || {});
    DovahHubI18n.setText(byId('family-editor-title'), (draft.id ? DovahHubI18n.message("s_4919765b8322") : DovahHubI18n.message("s_338662f7a3f2")));
    byId('family-name').value = draft.name; byId('family-role').value = draft.role;
    byId('family-parentage').value = draft.parentage; byId('family-stage').value = draft.stage;
    byId('family-adopted').checked = draft.adopted;
    DovahHubI18n.setText(byId('family-actor-label'), (draft.actor ? DovahHubI18n.message("s_551a118e2347", [draft.actor.toString(16).toUpperCase()]) : DovahHubI18n.message("s_066b04c20c7e")));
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
    say(DovahHubI18n.message("s_a55afb799745"));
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
  byId('family-unlink').addEventListener('click', function () { if (!draft) return; draft.actor = 0; draft.mergeId = 0; byId('family-merge-label').hidden = true; byId('family-merge').checked = false; DovahHubI18n.setText(byId('family-actor-label'), DovahHubI18n.message("s_066b04c20c7e")); this.disabled = true; });
  function showSearch(target) {
    if (!draft || pending) return;
    searchTarget = target; searchQuery = ''; byId('family-search').value = '';
    byId('family-search-panel').hidden = false; byId('family-search-results').replaceChildren();
    DovahHubI18n.setText(byId('family-search-status'), (target === 'parent' ? DovahHubI18n.message("s_4d395193fc98") : DovahHubI18n.message("s_945761645548")));
    byId('family-search').focus();
  }
  // DHUB-137: which slot a search fills is a key, never translated text (it was, so a pick always set the NPC).
  byId('family-find-actor').addEventListener('click', function () { showSearch('actor'); });
  byId('family-find-parent').addEventListener('click', function () { showSearch('parent'); });
  function search() {
    if (!draft || pending) return;
    searchQuery = byId('family-search').value.trim();
    byId('family-search-results').replaceChildren();
    if (searchQuery.length < 2) { DovahHubI18n.setText(byId('family-search-status'), DovahHubI18n.message("s_3c87d2e6e044")); return; }
    DovahHubI18n.setText(byId('family-search-status'), DovahHubI18n.message("s_1a6a5ba8c23d")); call('dovahhubFamilySearch', { query: searchQuery });
  }
  byId('family-search-go').addEventListener('click', search);
  byId('family-search').addEventListener('keydown', function (event) { if (event.key === 'Enter') { event.preventDefault(); search(); } });
  window.dovahhubFamilyCandidates = function (data) {
    if (!draft || !data || data.epoch !== snapshot.epoch || data.query !== searchQuery) return;
    const results = byId('family-search-results'); results.replaceChildren();
    const candidates = Array.isArray(data.candidates) ? data.candidates : [];
    DovahHubI18n.setText(byId('family-search-status'), (data.more ? DovahHubI18n.message("s_0f15d07ed49c") : DovahHubI18n.message("s_fec4113a5e31", [candidates.length])));
    candidates.forEach(function (candidate) {
      const item = button('', function () {
        if (!draft || pending) return;
        if (searchTarget === 'parent') { draft.otherParent = candidate.actor; draft.otherParentName = candidate.name; fillParents(); }
        else {
          draft.actor = candidate.actor; DovahHubI18n.setText(byId('family-actor-label'), DovahHubI18n.message("s_0708d47a7faf", [candidate.name, candidate.actor.toString(16).toUpperCase()])); byId('family-unlink').disabled = false;
          if (!byId('family-name').value.trim()) byId('family-name').value = candidate.name;
          const other = snapshot.members.find(function (m) { return m.actor === candidate.actor && m.id !== draft.id; });
          draft.mergeId = draft.id && other ? other.id : 0; byId('family-merge').checked = false;
          byId('family-merge-label').hidden = !draft.mergeId;
          DovahHubI18n.setText(byId('family-merge-text'), (other ? DovahHubI18n.message("s_ec19c364aa4a", [other.name]) : ''));
        }
        byId('family-search-panel').hidden = true;
      });
      item.append(el('strong', '', candidate.name), el('small', '', DovahHubI18n.message("s_0708d47a7faf", [(candidate.location || candidate.race || DovahHubI18n.message("s_4f20e4f5bc3d")), candidate.actor.toString(16).toUpperCase()])));
      results.appendChild(item);
    });
  };
  window.dovahhubSetFamily = function (data) {
    const nextEpoch = data && Number.isSafeInteger(data.epoch) ? data.epoch : 0;
    if (nextEpoch !== snapshot.epoch) { draft = null; pending = false; selected = 0; selectedParent = 0; removeArmed = 0; selectNewest = false; searchQuery = ''; byId('family-save').disabled = false; say(''); }
    snapshot = { available: !!data && data.available === true, epoch: nextEpoch, player: data && data.player || { name: P('Your character') },
      members: data && Array.isArray(data.members) ? data.members.filter(function (m) { return m && Number.isInteger(m.id) && typeof m.name === 'string' && (m.role === 'child' || m.role === 'spouse'); }) : [],
      providers: data && Array.isArray(data.providers) ? data.providers : [] };
    if (!snapshot.available) { draft = null; pending = false; selected = 0; selectedParent = 0; selectNewest = false; byId('family-save').disabled = false; }
    if (selectedParent && !parentFor(selectedParent)) selectedParent = 0;
    if (selectNewest && snapshot.members.length) { selected = Math.max.apply(null, snapshot.members.map(function (m) { return m.id; })); selectNewest = false; }
    if (!findMember(selected)) selected = snapshot.members.length ? snapshot.members[0].id : 0;
    render(true);
  };
  window.dovahhubFamilyReset = function () {
    snapshot = { available: false, epoch: 0, player: { name: P('Your character') }, members: [], providers: [] };
    draft = null; pending = false; selected = 0; selectedParent = 0; removeArmed = 0; searchQuery = '';
    // DHUB-260: the last save's editor goes with it, not when the next save's family arrives.
    selectNewest = false; byId('family-save').disabled = false; say(''); render(true);
  };
  window.dovahhubFamilyResult = function (data) {
    if (!data || data.epoch !== snapshot.epoch) return;
    pending = false; byId('family-save').disabled = false;
    byId('family-add').disabled = !snapshot.available;
    if (data && data.ok) { draft = null; removeArmed = 0; }
    else selectNewest = false;
    say((data && N(data.message) || DovahHubI18n.message("s_7a78d27f85c9"))); renderDetails();
  };
  // DHUB-110: other mods' gallery under the tree, asked when the page opens and when arms change (kMsgArmsChanged).
  // DHUB-204: modules.js moves it to the Arms tab when a module offers it; it is asked by whichever page holds it.
  function askGallery() { if (window.dovahhubModuleSectionsFor) window.dovahhubModuleSectionsFor('familyGallery', {}); }
  function galleryPage() { const gallery = byId('family-gallery'); return gallery ? gallery.closest('[data-route-panel]') : null; }
  window.dovahhubFamilyGalleryRefresh = function () { const page = galleryPage(); if (page && !page.hidden) askGallery(); };
  window.dovahhubFamilyEnter = function () { call('dovahhubFamilyGet'); if (galleryPage() === route) askGallery(); };
  window.dovahhubArmsEnter = function () { if (galleryPage() !== route) askGallery(); };
  byId('family-refresh').addEventListener('click', function () { if (draft) { say(DovahHubI18n.message("s_e3af01a0aaaa")); return; } window.dovahhubFamilyEnter(); });
  render();
})();
