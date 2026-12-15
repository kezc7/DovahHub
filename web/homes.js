/* Homes: the houses you own and who is there now. Text goes in with textContent. */
(function () {
  'use strict';
  const $ = function (id) { return document.getElementById(id); };
  const route = document.querySelector('[data-route-panel="homes"]');
  const ROLES = { spouse: DovahHubI18n.message("s_04aee080b498"), child: DovahHubI18n.message("s_6842c74c4d51"), following: DovahHubI18n.message("s_60e96b1bacd4"), here: DovahHubI18n.message("s_3a4595488ab8") };
  let data = null;
  let selected = '';
  let message = '';
  const P = DovahHubI18n.phrase, N = DovahHubI18n.native;
  function dotted(parts) {
    const joined = [];
    parts.filter(function (part) { return part && String(part); }).forEach(function (part, i) { if (i) joined.push(' · '); joined.push(part); });
    return DovahHubI18n.join(joined);
  }

  function el(tag, cls, text) {
    const n = document.createElement(tag);
    if (cls) n.className = cls;
    if (text !== undefined) DovahHubI18n.setText(n, text);
    return n;
  }
  function portraitOf(id) {
    const people = typeof latestPeople !== 'undefined' && Array.isArray(latestPeople) ? latestPeople : [];
    const companions = typeof latestCompanions !== 'undefined' && Array.isArray(latestCompanions) ? latestCompanions : [];
    const found = people.concat(companions).find(function (p) { return p && p.id === id && p.portrait; });
    return found ? found.portrait : '';
  }
  function request() {
    message = '';
    if (typeof window.dovahhubGetHomes === 'function') window.dovahhubGetHomes('{}');
    else render();
  }
  function action(action, key) {
    if (!data || typeof window.dovahhubHomesAction !== 'function') return;
    window.dovahhubHomesAction(JSON.stringify({ action: action, key: key, epoch: data.epoch }));
  }

  function render() {
    const list = $('homes-list');
    const body = $('homes-body');
    list.replaceChildren();
    body.replaceChildren();
    $('homes-side').replaceChildren();
    if (!data) { body.appendChild(el('p', 'hearth-detail-note', DovahHubI18n.message("s_bb105126658f"))); DovahHubI18n.setText($('homes-title'), DovahHubI18n.message("s_7488f1dc095a")); return; }
    if (!data.available) { body.appendChild(el('p', 'hearth-detail-note', DovahHubI18n.message("s_4cd87356ccfd"))); DovahHubI18n.setText($('homes-title'), DovahHubI18n.message("s_7488f1dc095a")); return; }
    const homes = Array.isArray(data.homes) ? data.homes : [];
    if (!homes.length) {
      DovahHubI18n.setText($('homes-title'), DovahHubI18n.message("s_62c8261f57d7"));
      body.appendChild(el('p', 'hearth-detail-note', DovahHubI18n.message("s_8b9239af981d")));
    } else {
      if (!homes.some(function (h) { return h.key === selected; })) selected = (homes.find(function (h) { return h.here; }) || homes[0]).key;
      homes.forEach(function (home) {
        const row = el('button', 'hearth-rail-item' + (home.key === selected ? ' is-selected' : ''));
        row.type = 'button';
        row.dataset.meridianId = 'home-' + home.key;
        row.setAttribute('aria-pressed', home.key === selected ? 'true' : 'false');
        const label = el('span');
        label.append(el('b', '', home.name), el('small', '', dotted([home.hold, home.confidence === 'possible' ? P('Ownership to check') : '', home.people.length ? P('{0} here now', [home.people.length]) : ''])));
        row.appendChild(label);
        row.addEventListener('click', function () { selected = home.key; render(); });
        list.appendChild(row);
      });
    }

    const home = homes.find(function (h) { return h.key === selected; });
    DovahHubI18n.setText($('homes-title'), (home ? home.name : DovahHubI18n.message("s_7488f1dc095a")));
    DovahHubI18n.setText($('homes-sub'), (home ? dotted([home.hold, home.here ? P('You are here now') : home.lastVisit ? P('Last here {0}', [N(home.lastVisit.date)]) : '']) : ''));

    if (home) {
      body.appendChild(el('div', 'hearth-detail-kicker', DovahHubI18n.message("s_3a4595488ab8")));
    }
    if (home && !home.people.length) {
      body.appendChild(el('p', 'hearth-detail-note', DovahHubI18n.message("s_07f3e6e90481")));
    } else if (home) {
      const grid = el('div', 'wf-homes-people');
      home.people.forEach(function (person) {
        const card = el('div', 'wf-homes-person');
        const face = el('div', 'wf-homes-face');
        const picture = portraitOf(person.id);
        if (picture && window.DovahHubPictures && window.DovahHubPictures.isPicture(picture)) {
          // DHUB-239: DovahHub's pictures aren't in the page folder; native sends each one.
          const img = document.createElement('img');
          img.alt = '';
          const missing = function () { img.remove(); DovahHubI18n.setText(face, (person.name || '?').charAt(0)); };
          img.addEventListener('error', missing);
          face.appendChild(img);
          window.DovahHubPictures.show(img, picture, missing);
        } else {
          DovahHubI18n.setText(face, (person.name || '?').charAt(0));
        }
        const text = el('div');
        text.append(el('b', '', person.name), el('small', '', (ROLES[person.role] || DovahHubI18n.message("s_3a4595488ab8"))));
        card.append(face, text);
        grid.appendChild(card);
      });
      body.appendChild(grid);
    }

    const side = $('homes-side');
    const hidden = Array.isArray(data.hidden) ? data.hidden : [];
    side.appendChild(el('div', 'hearth-detail-kicker', DovahHubI18n.message("s_1ab680e0ebc3")));
    if (data.currentCandidate) {
      const candidate = data.currentCandidate;
      side.appendChild(el('p', 'hearth-detail-note', DovahHubI18n.message("s_2b08777648e8", [candidate.name])));
      side.appendChild(button(DovahHubI18n.message("s_9e0a342f39a7"), function () {
        // DovahHub's own question box: window.confirm shows nothing in the game's web view.
        const text = P('Add {0} to your owned homes for this save?', [candidate.name]);
        (window.dovahhubConfirm ? window.dovahhubConfirm({ text: text, yes: P('Add') }) : Promise.resolve(window.confirm(String(text))))
          .then(window.DovahHubSave.forSave(function (yes) { if (yes) action('confirm', candidate.key); }));  // DHUB-260: this save's
      }, false));
    }
    if (message) side.appendChild(el('p', 'hearth-detail-note', N(message)));
    if (home) {
      side.appendChild(el('p', 'hearth-detail-note', home.confidence === 'possible' ? DovahHubI18n.message("s_709513601e85") : DovahHubI18n.message("s_ec513e22dfea")));
      const hide = button(DovahHubI18n.message("s_ab1b0fa252ae"), function () { action('hide', home.key); }, false);
      side.appendChild(hide);
    }
    if (hidden.length) {
      side.appendChild(el('div', 'hearth-detail-kicker', DovahHubI18n.message("s_f5797032e35f")));
      hidden.forEach(function (entry) {
        const row = el('div', 'wf-homes-hidden');
        row.append(el('span', '', dotted([entry.name && entry.name !== 'Hidden home' ? entry.name : P('Hidden home'), entry.hold])), button(DovahHubI18n.message("s_3cbe6d6b9a8d"), function () { action('restore', entry.key); }, false));
        side.appendChild(row);
      });
    }
    if (!home) return;
    side.appendChild(el('div', 'hearth-detail-kicker', DovahHubI18n.message("s_2765c87cda1b")));
    const facts = el('dl', 'hearth-facts');
    const fact = function (name, value) { const row = el('div'); row.append(el('dt', '', name), el('dd', '', (value || '—'))); facts.appendChild(row); };
    fact(DovahHubI18n.message("s_3bd32832287a"), home.hold);
    fact(DovahHubI18n.message("s_905cb326c779"), home.here ? DovahHubI18n.message("s_3a4595488ab8") : home.lastVisit ? DovahHubI18n.message("s_f18a0f7a97cc", [home.lastVisit.date]) : DovahHubI18n.message("s_2800a842cf74"));
    fact(DovahHubI18n.message("s_04aee080b498"), (home.people.filter(function (p) { return p.role === 'spouse'; }).map(function (p) { return p.name; }).join(', ') || DovahHubI18n.message("s_f3bbc195b205")));
    fact(DovahHubI18n.message("s_dcf75191c585"), (home.people.filter(function (p) { return p.role === 'child'; }).map(function (p) { return p.name; }).join(', ') || DovahHubI18n.message("s_f3bbc195b205")));
    side.appendChild(facts);
    side.appendChild(el('p', 'hearth-detail-note', DovahHubI18n.message("s_fb103edfd45c")));
  }

  function button(label, handler, disabled) {
    const node = el('button', 'hearth-proof-button', label);
    node.type = 'button'; node.disabled = !!disabled; node.addEventListener('click', handler); return node;
  }

  window.dovahhubSetHomes = function (next) {
    if (!next || typeof next !== 'object') return;
    data = next;
    if (!route.hidden) render();
  };
  window.dovahhubHomesEnter = function () { render(); request(); };
  window.dovahhubHomesReset = function () { data = null; selected = ''; message = ''; };  // DHUB-260: the last save's note too
  window.dovahhubHomesResult = function (result) {
    if (!data || (result && 'epoch' in result && result.epoch !== data.epoch)) return;  // DHUB-260: for the last save
    message = result && result.message ? result.message : ''; if (result && result.ok) message = result.message; render(); };
}());
