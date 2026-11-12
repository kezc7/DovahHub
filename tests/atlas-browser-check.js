// node tests/module-host-browser-check.js --check tests/atlas-browser-check.js [screenshot.png]
// DHUB-95/96: the Map's layer list and layers. It asks native once the map has a world; the panel lists the layers
// with their remembered switches; Your Story and Homes draw pins that keep their size; the trail draws a path per
// session, older ones marked to hide while the map moves; nothing is redrawn while it moves; a switch is sent and
// redraws; Journey > Sessions lists sessions and Show route on map turns that session's route on. Simulated native.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (predicate, what) => { for (let i = 0; i < 150; ++i) { if (predicate()) return; await wait(30); } throw new Error('Timed out: ' + what); };
  const W = 'Skyrim.esm|0x3C';
  const asks = [], changes = [];
  const route = n => ({ id: n, start: n, end: n + 0.1, open: n === 5, legs: [[[-40000 + n * 9000, -20000], [-30000 + n * 9000, 0], [-20000 + n * 9000, 10000]]] });
  const atlas = () => ({
    epoch: 2, world: W, list: [{ id: 'story', source: 'hub', default: true }, { id: 'homes', source: 'hub', default: true }, { id: 'trail', source: 'hub', default: true }, { id: 'session', source: 'hub', default: false },
      { id: 'stable.horses', source: 'stable', title: 'Horses', moduleTitle: 'DovahStable', default: true },
      { id: 'kills', source: 'hub', default: true }, { id: 'parchment', source: 'hub', default: false }],
    layers: { story: true, homes: true, trail: true, session: false, 'stable.horses': true, kills: true, parchment: false },
    kills: { cell: 2048, cells: [[3, 4, 1], [3, 5, 12], [-2, 1, 3]] },
    // DHUB-97: a fake provider's layer, as native cleaned it.
    modules: [{ id: 'stable.horses', title: 'Horses', pins: [{ x: 15000, y: -12000, title: 'Frost', icon: 'horse', open: 'people' }], lines: [{ points: [[0, 0], [15000, -12000]], style: 'link' }] }],
    story: [{ x: 20000, y: 30000, id: 7, kind: 'discovery', subject: 'Bleak Falls Barrow', location: 'Bleak Falls Barrow', date: 'Tirdas, 3rd of Last Seed, 4E 201' }],
    homes: [{ x: 5000, y: -5000, name: 'Breezehome', people: ['Lydia'], here: false }],
    trail: { sessions: [1, 2, 3, 4, 5].map(route), grid: [[-12, -6], [-11, -6]], cell: 4096 },
    sessions: [5, 4, 3, 2, 1].map(n => ({ id: n, start: n, end: n + 0.1, open: n === 5, points: 3, worlds: [W], startDate: 'Morndas, ' + n + 'th of Last Seed, 4E 201, 9:00 AM', endDate: '' }))
  });
  window.dovahhubAtlasGet = raw => { asks.push(JSON.parse(raw)); setTimeout(() => window.dovahhubSetAtlas(atlas()), 10); };
  window.dovahhubAtlasChange = raw => { changes.push(JSON.parse(raw)); };

  document.querySelector('.hearth-route-tab[data-route="map"]').click();
  window.dovahhubSetMap({ markers: [{ name: 'Whiterun', x: 0, y: 0, world: W, type: 'city', known: true, canTravel: true },
    { name: 'Riverwood', x: 10000, y: -30000, world: W, type: 'town', known: true, canTravel: true },
    { name: 'Dawnstar', x: 40000, y: 90000, world: W, type: 'town', known: true, canTravel: true },
    { name: 'Riften', x: 150000, y: -100000, world: W, type: 'city', known: true, canTravel: true }],
    worlds: [{ id: W, name: 'Skyrim', map: null }], player: { x: 0, y: 0, world: W, heading: 0 } });
  await until(() => asks.length >= 1, 'the ask');
  verify(asks[0].world === W, 'it asks for the world the map shows');
  await until(() => !document.getElementById('atlas-panel').hidden && document.querySelectorAll('[data-atlas-layer]').length === 7, 'the panel');
  verify(document.querySelector('[data-atlas-layer="story"]').checked && !document.querySelector('[data-atlas-layer="session"]').checked, 'the switches are the remembered ones');
  await wait(400);
  const host = document.getElementById('location-map-layers');
  verify(host.querySelectorAll('.wf-atlas-pin--story').length === 1 && host.querySelectorAll('.wf-atlas-pin--home').length === 1, 'Your Story and Homes draw their pins');
  verify(/Breezehome: Lydia/.test(host.querySelector('.wf-atlas-pin--home title').textContent), 'a home says who is there');
  const routes = host.querySelectorAll('.wf-atlas-route');
  verify(routes.length === 5 && host.querySelectorAll('.wf-atlas-route.is-old').length === 2 && host.querySelectorAll('.wf-atlas-grid rect').length === 2, 'a path per session; the older ones hide while moving; the grid');
  verify(Number(routes[4].getAttribute('opacity')) > Number(routes[0].getAttribute('opacity')), 'newest strongest');
  verify(getComputedStyle(routes[0]).getPropertyValue('vector-effect') === 'non-scaling-stroke', 'routes keep their width at every zoom');
  const pinBefore = host.querySelector('.wf-atlas-pin--story').getAttribute('transform');
  document.getElementById('map-zoom-in').click();
  await wait(400);
  verify(host.querySelector('.wf-atlas-pin--story').getAttribute('transform') !== pinBefore, 'pins rescale with the zoom, keeping their size on screen');
  // Moving: a switch waits for the map to settle.
  document.getElementById('location-map').classList.add('is-moving');
  document.querySelector('[data-atlas-layer="story"]').click();
  verify(changes.length === 1 && changes[0].action === 'layer' && changes[0].id === 'story' && changes[0].on === false, 'a switch is sent');
  verify(host.querySelectorAll('.wf-atlas-pin--story').length === 1, 'nothing is redrawn while the map moves');
  document.getElementById('location-map').classList.remove('is-moving');
  window.dovahhubAtlasSettled();
  verify(host.querySelectorAll('.wf-atlas-pin--story').length === 0, 'it redraws once settled');

  // DHUB-97: another mod's layer: its switch named with its mod, its pins and lines drawn, a pin opens its tab, and a
  // "mapLayerChanged" push asks again.
  const horses = document.querySelector('[data-atlas-layer="stable.horses"]');
  verify(horses && horses.checked && /Horses/.test(horses.parentNode.textContent) && /DovahStable/.test(horses.parentNode.textContent), 'another mod layer is listed under its mod');
  verify(host.querySelectorAll('.wf-atlas-pin--module').length === 1 && host.querySelectorAll('.wf-atlas-line--link').length === 1, 'its pins and lines are drawn');
  verify(/Frost/.test(host.querySelector('.wf-atlas-pin--module title').textContent), 'a pin is titled');
  const asked = asks.length;
  window.dovahhubModulePush('stable', { mapLayerChanged: 'horses' });
  verify(asks.length === asked + 1, 'its "mapLayerChanged" push asks again');
  await wait(60);
  host.querySelector('.wf-atlas-pin--module').dispatchEvent(new MouseEvent('click', { bubbles: true }));
  verify(document.querySelector('.hearth-route-tab[data-route="people"]').classList.contains('is-active'), 'a pin opens the tab it names');
  document.querySelector('.hearth-route-tab[data-route="map"]').click();
  await wait(60);

  // DHUB-98: where you fight, and the parchment style.
  verify(host.querySelectorAll('.wf-atlas-heat circle').length === 3, 'a glow per cell with kills');
  const glows = Array.from(host.querySelectorAll('.wf-atlas-heat circle')).map(c => Number(c.getAttribute('opacity')));
  verify(glows[1] > glows[0], 'stronger where more kills were');
  const routeBefore = host.querySelector('.wf-atlas-route').getAttribute('d');
  document.querySelector('[data-atlas-layer="parchment"]').click();
  await wait(60);
  verify(document.querySelector('.hearth-map-view').classList.contains('is-parchment') && getComputedStyle(document.getElementById('location-map-image')).filter.includes('sepia'), 'parchment: the terrain in sepia');
  verify(host.querySelector('.wf-atlas-route').getAttribute('d') !== routeBefore, 'and the lines drawn by hand');
  document.querySelector('[data-atlas-layer="parchment"]').click();
  await wait(60);
  verify(host.querySelector('.wf-atlas-route').getAttribute('d') === routeBefore && !document.querySelector('.hearth-map-view').classList.contains('is-parchment'), 'off again: as before');

  // Journey > Sessions: the list, and a route on the map.
  document.querySelector('.hearth-route-tab[data-route="journey"]').click();
  document.querySelector('#journey-rail [data-kind="sessions"]').click();
  await until(() => document.querySelectorAll('#journey-list .wf-atlas-session-row').length === 5, 'the sessions');
  verify(/This session/.test(document.querySelector('#journey-list .wf-atlas-session-row').textContent), 'the current session first');
  document.querySelectorAll('#journey-list .wf-atlas-session-row button')[2].click();
  await until(() => !document.querySelector('[data-route-panel="map"]').hidden, 'the map');
  await until(() => document.querySelector('#location-map-layers .wf-atlas-session'), 'the chosen route');
  verify(changes.some(c => c.id === 'session' && c.on === true), 'Show route on map turns that session on');
  return checks;
};
