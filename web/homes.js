/* Homes: the houses you own and who is there now. Text goes in with textContent. */
(function () {
  'use strict';
  const $ = function (id) { return document.getElementById(id); };
  const route = document.querySelector('[data-route-panel="homes"]');
  const ROLES = { spouse: 'Spouse', child: 'Child', following: 'Following you', here: 'Here now' };
  let data = null;
  let selected = '';
  let message = '';

  function el(tag, cls, text) {
    const n = document.createElement(tag);
    if (cls) n.className = cls;
    if (text !== undefined) n.textContent = text;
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
    if (!data) { body.appendChild(el('p', 'hearth-detail-note', 'Open Homes in Skyrim to see your houses.')); $('homes-title').textContent = 'Homes'; return; }
    if (!data.available) { body.appendChild(el('p', 'hearth-detail-note', 'Load a save to see your houses.')); $('homes-title').textContent = 'Homes'; return; }
    const homes = Array.isArray(data.homes) ? data.homes : [];
    if (!homes.length) {
      $('homes-title').textContent = 'No home yet';
      body.appendChild(el('p', 'hearth-detail-note', 'Houses you buy or build show here, with who is in them now.'));
    } else {
      if (!homes.some(function (h) { return h.key === selected; })) selected = (homes.find(function (h) { return h.here; }) || homes[0]).key;
      homes.forEach(function (home) {
        const row = el('button', 'hearth-rail-item' + (home.key === selected ? ' is-selected' : ''));
        row.type = 'button';
        row.dataset.meridianId = 'home-' + home.key;
        row.setAttribute('aria-pressed', home.key === selected ? 'true' : 'false');
        const label = el('span');
        label.append(el('b', '', home.name), el('small', '', [home.hold, home.confidence === 'possible' ? 'Ownership to check' : '', home.people.length ? home.people.length + ' here now' : ''].filter(Boolean).join(' · ')));
        row.appendChild(label);
        row.addEventListener('click', function () { selected = home.key; render(); });
        list.appendChild(row);
      });
    }

    const home = homes.find(function (h) { return h.key === selected; });
    $('homes-title').textContent = home ? home.name : 'Homes';
    $('homes-sub').textContent = home ? [home.hold, home.here ? 'You are here now' : home.lastVisit ? 'Last here ' + home.lastVisit.date : ''].filter(Boolean).join(' · ') : '';

    if (home) {
      body.appendChild(el('div', 'hearth-detail-kicker', 'Here now'));
    }
    if (home && !home.people.length) {
      body.appendChild(el('p', 'hearth-detail-note', 'None of the people you know are here at the moment.'));
    } else if (home) {
      const grid = el('div', 'wf-homes-people');
      home.people.forEach(function (person) {
        const card = el('div', 'wf-homes-person');
        const face = el('div', 'wf-homes-face');
        const picture = portraitOf(person.id);
        if (picture) {
          const img = document.createElement('img');
          img.src = picture; img.alt = '';
          img.addEventListener('error', function () { img.remove(); face.textContent = (person.name || '?').charAt(0); });
          face.appendChild(img);
        } else {
          face.textContent = (person.name || '?').charAt(0);
        }
        const text = el('div');
        text.append(el('b', '', person.name), el('small', '', ROLES[person.role] || 'Here now'));
        card.append(face, text);
        grid.appendChild(card);
      });
      body.appendChild(grid);
    }

    const side = $('homes-side');
    const hidden = Array.isArray(data.hidden) ? data.hidden : [];
    side.appendChild(el('div', 'hearth-detail-kicker', 'Manage homes'));
    if (message) side.appendChild(el('p', 'hearth-detail-note', message));
    if (home) {
      side.appendChild(el('p', 'hearth-detail-note', home.confidence === 'possible'
        ? 'Ownership could not be confirmed from the game records. Keep it if this is your home, or hide it here. Hidden homes stay recorded and will not return during rediscovery.'
        : 'Not a home? Hide it here. Hidden homes stay recorded and will not return during rediscovery.'));
      const hide = button('Hide from Homes', function () { action('hide', home.key); }, false);
      side.appendChild(hide);
    }
    if (hidden.length) {
      side.appendChild(el('div', 'hearth-detail-kicker', 'Hidden homes'));
      hidden.forEach(function (entry) {
        const row = el('div', 'wf-homes-hidden');
        row.append(el('span', '', [entry.name || 'Hidden home', entry.hold].filter(Boolean).join(' · ')), button('Restore', function () { action('restore', entry.key); }, false));
        side.appendChild(row);
      });
    }
    if (!home) return;
    side.appendChild(el('div', 'hearth-detail-kicker', 'This home'));
    const facts = el('dl', 'hearth-facts');
    const fact = function (name, value) { const row = el('div'); row.append(el('dt', '', name), el('dd', '', value || '—')); facts.appendChild(row); };
    fact('Hold', home.hold);
    fact('You', home.here ? 'Here now' : home.lastVisit ? 'Last here ' + home.lastVisit.date : 'Not visited since DovahHub began counting');
    fact('Spouse', home.people.filter(function (p) { return p.role === 'spouse'; }).map(function (p) { return p.name; }).join(', ') || 'Not here now');
    fact('Children', home.people.filter(function (p) { return p.role === 'child'; }).map(function (p) { return p.name; }).join(', ') || 'Not here now');
    side.appendChild(facts);
    side.appendChild(el('p', 'hearth-detail-note', 'Who is here is who is in the house right now, among the people you know. Family’s spouse and children are named as such.'));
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
  window.dovahhubHomesReset = function () { data = null; selected = ''; };
  window.dovahhubHomesResult = function (result) { message = result && result.message ? result.message : ''; if (result && result.ok) message = result.message; render(); };
}());
