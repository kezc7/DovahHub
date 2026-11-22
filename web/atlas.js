// DHUB-95/96 (and DHUB-97/98's layers): the Map's layer list and what each layer draws. Layers go into
// #location-map-layers, under the place pins, in the picture's own units; pins keep their size on screen like the
// map's own. Nothing is added or removed while the map moves: a change waits for it to settle. The trail's older
// routes hide while it moves (atlas.css), so panning stays light. Also Journey > Sessions. Native: hub/Atlas.inc.
(function () {
  'use strict';
  const P = function (text, values) { return DovahHubI18n.phrase(text, values); };
  const $ = function (id) { return document.getElementById(id); };
  const NS = 'http://www.w3.org/2000/svg';
  const host = $('location-map-layers');
  const panel = $('atlas-panel');
  const body = $('atlas-layers');
  const ICONS = { horse: 'st-follow', chest: 'nav-loot', home: 'loc-towns', camp: 'loc-camps', flag: 'map-flag', person: 'nav-people', trophy: 'ui-star', star: 'ui-star', dot: 'map-target' };
  let data = null;
  let world = null;
  let pending = false;
  let sessionId = 0;
  let pins = [];

  function titles() {
    return {
      story: [P('Your Story'), P('A pin per moment')], homes: [P('Homes'), P('Who is there')],
      trail: [P('Trail'), P('Where you have walked, newest strongest')], session: [P('One session'), P('Picked here or from Journey')],
      kills: [P('Where you fight'), P('Where your kills were')], parchment: [P('Parchment'), P('Ink on old paper')]
    };
  }
  function bridge() { return window.dovahhubMapBridge; }
  function el(tag, attrs, text) {
    const node = document.createElementNS(NS, tag);
    Object.keys(attrs || {}).forEach(function (name) { node.setAttribute(name, attrs[name]); });
    if (text !== undefined) DovahHubI18n.setText(node, text);
    return node;
  }
  function html(tag, cls, text) {
    const node = document.createElement(tag);
    if (cls) node.className = cls;
    if (text !== undefined) DovahHubI18n.setText(node, text);
    return node;
  }
  function on(id) { return !!(data && data.layers && data.layers[id]); }
  function ask() {
    const b = bridge();
    world = b ? b.world() : null;
    if (typeof window.dovahhubAtlasGet === 'function') window.dovahhubAtlasGet(JSON.stringify({ world: world || '' }));
  }
  function setLayer(id, value) {
    if (!data) return;
    data.layers[id] = value;
    if (typeof window.dovahhubAtlasChange === 'function') window.dovahhubAtlasChange(JSON.stringify({ action: 'layer', id: id, on: value, world: world || '' }));
    if (id === 'parchment') document.querySelector('.hearth-map-view').classList.toggle('is-parchment', value);
    draw();
  }

  // DHUB-98: in the parchment style lines look hand-drawn: each point moves a little, the same way every time.
  function jitter(i, j) {
    const h = Math.sin(i * 12.9898 + j * 78.233) * 43758.5453;
    return (h - Math.floor(h) - 0.5) * 1.6;
  }
  function pathOf(legs) {
    const b = bridge();
    const ink = on('parchment');
    return legs.map(function (leg, l) {
      return leg.map(function (point, i) {
        const q = b.toPlane(point[0], point[1]);
        const x = q[0] + (ink ? jitter(i, l) : 0), y = q[1] + (ink ? jitter(l, i + 7) : 0);
        return (i ? 'L' : 'M') + x.toFixed(1) + ' ' + y.toFixed(1);
      }).join('');
    }).join('');
  }
  function pin(x, y, icon, cls, title) {
    const q = bridge().toPlane(x, y);
    const g = el('g', { class: 'wf-atlas-pin ' + (cls || '') });
    g.append(el('circle', { class: 'wf-atlas-pin__halo', r: '11' }), el('use', { href: '#' + (ICONS[icon] || icon || 'map-target'), x: '-8', y: '-8', width: '16', height: '16' }));
    if (title) g.appendChild(el('title', {}, title));
    pins.push({ el: g, x: q[0], y: q[1] });
    return g;
  }
  function rescale(k) {
    pins.forEach(function (p) { p.el.setAttribute('transform', 'translate(' + p.x.toFixed(1) + ' ' + p.y.toFixed(1) + ') scale(' + Number(k).toFixed(4) + ')'); });
  }

  // Everything a layer draws, in the order they stack: grid, trail, routes, lines, pins.
  function draw() {
    const b = bridge();
    if (!data || !b) return;
    if (b.moving()) { pending = true; return; }
    pending = false;
    host.replaceChildren();
    pins = [];
    if (!data.world || data.world !== b.world() || !b.toPlane(0, 0)) return;
    const trail = data.trail || { sessions: [], grid: [], cell: 4096 };
    if (on('trail')) {
      const grid = el('g', { class: 'wf-atlas-grid' });
      (trail.grid || []).forEach(function (cell) {
        const a = b.toPlane(cell[0] * trail.cell, (cell[1] + 1) * trail.cell), c = b.toPlane((cell[0] + 1) * trail.cell, cell[1] * trail.cell);
        grid.appendChild(el('rect', { x: Math.min(a[0], c[0]).toFixed(1), y: Math.min(a[1], c[1]).toFixed(1), width: Math.abs(c[0] - a[0]).toFixed(1), height: Math.abs(c[1] - a[1]).toFixed(1) }));
      });
      host.appendChild(grid);
      const routes = el('g', { class: 'wf-atlas-trail' });
      const sessions = trail.sessions || [];
      sessions.forEach(function (session, i) {
        const age = sessions.length - 1 - i;
        routes.appendChild(el('path', { d: pathOf(session.legs), class: 'wf-atlas-route' + (age >= 3 ? ' is-old' : ''), opacity: String(Math.max(0.25, 1 - age * 0.18)) }));
      });
      host.appendChild(routes);
    }
    // DHUB-98: where you fight, a soft glow per cell, stronger where more kills were.
    if (on('kills') && data.kills && data.kills.cells && data.kills.cells.length) {
      const heat = el('g', { class: 'wf-atlas-heat' });
      const defs = el('defs');
      const gradient = el('radialGradient', { id: 'wf-atlas-heat-glow' });
      gradient.append(el('stop', { offset: '0', class: 'wf-atlas-heat__core' }), el('stop', { offset: '1', class: 'wf-atlas-heat__edge' }));
      defs.appendChild(gradient);
      heat.appendChild(defs);
      const most = Math.max.apply(null, data.kills.cells.map(function (c) { return c[2]; }));
      const size = data.kills.cell;
      data.kills.cells.forEach(function (c) {
        const centre = b.toPlane((c[0] + 0.5) * size, (c[1] + 0.5) * size), edge = b.toPlane((c[0] + 1.6) * size, (c[1] + 0.5) * size);
        const r = Math.abs(edge[0] - centre[0]);
        heat.appendChild(el('circle', { cx: centre[0].toFixed(1), cy: centre[1].toFixed(1), r: r.toFixed(1), fill: 'url(#wf-atlas-heat-glow)',
          opacity: (0.25 + 0.75 * Math.log(1 + c[2]) / Math.log(1 + most)).toFixed(2) }));
      });
      host.appendChild(heat);
    }
    if (on('session') && sessionId) {
      const chosen = (trail.sessions || []).find(function (s) { return s.id === sessionId; });
      if (chosen) host.appendChild(el('path', { d: pathOf(chosen.legs), class: 'wf-atlas-session' }));
    }
    if (window.dovahhubAtlasDrawExtra) window.dovahhubAtlasDrawExtra(host, data, { el: el, pin: pin, pathOf: pathOf, on: on, bridge: b });
    const marks = el('g', { class: 'wf-atlas-pins' });
    (data.modules || []).forEach(function (layer) {
      if (!on(layer.id)) return;
      (layer.lines || []).forEach(function (line) { marks.appendChild(el('path', { d: pathOf([line.points || []]), class: 'wf-atlas-line wf-atlas-line--' + (line.style === 'route' ? 'route' : 'link') })); });
      (layer.pins || []).forEach(function (p) {
        const node = marks.appendChild(pin(p.x, p.y, p.icon, 'wf-atlas-pin--module', p.title));
        if (p.open) node.addEventListener('click', function () {
          // "open": a tab id, DovahHub's own or a module's.
          // DHUB-186: the id is a module's, so it's escaped into the selector.
          const id = CSS.escape(String(p.open));
          const tab = document.querySelector('.hearth-route-tab[data-route="' + id + '"]') || document.querySelector('.hearth-route-tab[data-route="module-' + id + '"]');
          if (tab) tab.click();
        });
      });
    });
    if (on('homes')) (data.homes || []).forEach(function (home) {
      marks.appendChild(pin(home.x, home.y, 'home', 'wf-atlas-pin--home' + (home.here ? ' is-here' : ''), home.people && home.people.length ? DovahHubI18n.join([home.name, ': ', home.people.join(', ')]) : home.name));
    });
    if (on('story')) (data.story || []).forEach(function (moment) {
      marks.appendChild(pin(moment.x, moment.y, 'star', 'wf-atlas-pin--story', DovahHubI18n.join([moment.subject || moment.location || '', moment.date ? ' · ' + String(moment.date).split(',').slice(0, 2).join(',') : ''])));
    });
    host.appendChild(marks);
    const k = b.unitsPerPx();
    if (k) rescale(k);
  }

  function renderPanel() {
    body.replaceChildren();
    if (!data) return;
    const names = titles();
    const row = function (id, title, sub) {
      const label = html('label', 'wf-atlas-layer');
      const box = document.createElement('input');
      box.type = 'checkbox';
      box.checked = on(id);
      box.dataset.atlasLayer = id;
      box.addEventListener('change', function () { setLayer(id, box.checked); });
      const text = html('span');
      text.append(html('b', '', title));
      if (sub) text.appendChild(html('small', '', sub));
      label.append(box, text);
      body.appendChild(label);
      return label;
    };
    (data.list || []).forEach(function (layer) {
      if (layer.source !== 'hub' || layer.id === 'parchment') return;
      const name = names[layer.id] || [layer.id, ''];
      const label = row(layer.id, name[0], name[1]);
      if (layer.id === 'session') {
        const select = window.DovahHubChoices.create();  // DHUB-135: a dropdown button, never a <select>
        DovahHubI18n.setAttribute(select, 'aria-label', P('Choose a session'));
        (data.sessions || []).forEach(function (session) {
          const option = document.createElement('option');
          option.value = String(session.id);
          DovahHubI18n.setText(option, String(session.startDate || '').split(',').slice(0, 2).join(',') + (session.open ? ' · ' + P('now') : ''));
          select.appendChild(option);
        });
        if (!sessionId && data.sessions && data.sessions.length) sessionId = data.sessions[0].id;
        select.value = String(sessionId);
        select.addEventListener('change', function () { sessionId = Number(select.value) || 0; draw(); });
        label.appendChild(select);
      }
    });
    const modules = (data.list || []).filter(function (layer) { return layer.source !== 'hub'; });
    if (modules.length) {
      body.appendChild(html('div', 'wf-atlas-sep'));
      modules.forEach(function (layer) { row(layer.id, layer.title || layer.id, layer.moduleTitle || ''); });
    }
    // DHUB-98: the parchment style, a switch of its own under the layers.
    if ((data.list || []).some(function (layer) { return layer.id === 'parchment'; })) {
      body.appendChild(html('div', 'wf-atlas-sep'));
      row('parchment', names.parchment[0], names.parchment[1]);
    }
  }

  window.dovahhubSetAtlas = function (next) {
    if (!next || typeof next !== 'object') return;
    data = next;
    if (!data.layers) data.layers = {};
    panel.hidden = false;
    document.querySelector('.hearth-map-view').classList.toggle('is-parchment', on('parchment'));
    renderPanel();
    draw();
    if (window.dovahhubJourneySessionsShown && window.dovahhubJourneySessionsShown()) window.dovahhubJourneySessionsRefresh();
  };
  window.dovahhubAtlasWorld = function (id) {
    if (id && id !== world) ask();
    else draw();
  };
  window.dovahhubAtlasRescale = function (k) { rescale(k); };
  // DHUB-97: a module's pins moved: ask again while the Map is on screen and that layer is on.
  window.dovahhubAtlasLayerChanged = function (module, layer) {
    const route = document.querySelector('[data-route-panel="map"]');
    if (route && !route.hidden && on(module + '.' + layer)) ask();
  };
  window.dovahhubAtlasSettled = function () { if (pending) draw(); };
  window.dovahhubAtlasShowSession = function (id) {
    sessionId = id;
    if (data) setLayer('session', true);
    const tab = document.querySelector('.hearth-route-tab[data-route="map"]');
    if (tab) tab.click();
    ask();
  };
  window.dovahhubAtlasReset = function () { data = null; world = null; sessionId = 0; host.replaceChildren(); pins = []; };
  $('atlas-toggle').addEventListener('click', function () {
    const open = body.hidden;
    body.hidden = !open;
    $('atlas-toggle').setAttribute('aria-expanded', open ? 'true' : 'false');
  });

  // ---- Journey > Sessions -------------------------------------------------------------------------------------
  let journeyHost = null, journeyCount = null;
  window.dovahhubJourneySessionsShown = function () { return !!journeyHost && journeyHost.isConnected && !journeyHost.closest('[hidden]'); };
  window.dovahhubJourneySessionsRefresh = function () { if (journeyHost) window.dovahhubRenderJourneySessions(journeyHost, journeyCount); };
  window.dovahhubRenderJourneySessions = function (list, count, title) {
    journeyHost = list;
    journeyCount = count;
    if (title) DovahHubI18n.setText(title, P('Sessions'));
    const sessions = (data && data.sessions) || null;
    list.replaceChildren();
    if (!sessions) {
      list.appendChild(html('p', 'wf-wardrobe-empty', P('Loading your sessions…')));
      ask();
      return;
    }
    DovahHubI18n.setText(count, P('{0} sessions', [sessions.length]));
    const counter = $('journey-sessions-count');
    if (counter) DovahHubI18n.setText(counter, String(sessions.length));
    if (!sessions.length) {
      list.appendChild(html('p', 'wf-wardrobe-empty', P('A session is the time from loading a save to the next load. Its route appears once you have walked outdoors.')));
      return;
    }
    sessions.forEach(function (session) {
      const row = html('div', 'hearth-journey-entry wf-atlas-session-row');
      const text = html('span');
      text.append(html('b', '', String(session.startDate || '').split(',').slice(0, 2).join(',')),
        html('small', '', session.open ? P('This session · {0} points so far', [session.points]) : P('{0} points of route', [session.points])));
      const show = html('button', 'hearth-proof-button wf-wardrobe-small', P('Show route on map'));
      show.type = 'button';
      show.disabled = !session.points;
      show.addEventListener('click', function () { window.dovahhubAtlasShowSession(session.id); });
      row.append(text, show);
      list.appendChild(row);
    });
  };
}());
