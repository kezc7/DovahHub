// node tests/module-host-browser-check.js --check tests/people-place-browser-check.js
// DHUB-121: People's Location picture is a crop of DovahHub's own map at the person's place, with a pin, and the
// interior they're in named under it; with nowhere known there's no picture box and no Show on Map. The Map's
// location details follow the same rule, and no stock location picture is left. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async fn => { for (let i = 0; i < 60; ++i) { if (fn()) return true; await wait(50); } return false; };
  await DovahHubI18n.setLanguage('en', false);
  window.dovahhubSetModules([]);
  window.dovahhubSetSettings({ modules: [], nativeItem3D: true, autoPortraits: false });
  // A world 1000 x 500 pixels over x -100000..100000, y -50000..50000 (any picture will do in the test).
  const world = { id: 'Skyrim.esm|0x3C', name: 'Skyrim', map: { file: 'art/landscape.svg', width: 1000, height: 500, left: -100000, right: 100000, top: 50000, bottom: -50000 } };
  window.dovahhubSetMap({ markers: [{ name: 'Whiterun', x: 20000, y: -10000, world: world.id, type: 1, known: true, hold: 'Whiterun Hold' }], worlds: [world] });
  document.querySelector('.hearth-route-tab[data-route="people"]').click();
  await wait(100);
  const people = [
    { id: 'Skyrim.esm|0x13BB1', name: 'Lydia', refId: 0xA2C94, loaded: true, race: 'Nord', location: 'Whiterun', hold: 'Whiterun Hold', place: { world: world.id, x: 20000, y: -10000, inside: '', from: 'here' } },
    { id: 'Skyrim.esm|0x13BBD', name: 'Proventus', refId: 0x13BBD, loaded: false, race: 'Imperial', location: 'Dragonsreach', hold: 'Whiterun Hold', place: { world: world.id, x: 21000, y: -9000, inside: 'Dragonsreach', from: 'door' } },
    { id: 'Skyrim.esm|0xCAFE', name: 'The Messenger', refId: 0xCAFE, loaded: false, race: 'Dragon', location: '', hold: '', place: null },
    { id: 'Skyrim.esm|0xBEEF', name: 'Far Away', refId: 0xBEEF, loaded: false, race: 'Nord', location: 'Solstheim', hold: '', place: { world: 'Dragonborn.esm|0x1', x: 0, y: 0, inside: '', from: 'here' } }];
  window.dovahhubSetPeople({ people });
  const figure = document.getElementById('person-location-figure'), art = document.getElementById('person-location-art');
  const inside = document.getElementById('person-location-inside'), showOnMap = document.getElementById('person-show-on-map');
  const card = figure.closest('.hearth-location-card');
  const allChip = document.querySelector('#people-filter-rail [data-filter="all"], [data-filter="all"]');
  if (allChip) allChip.click();
  await wait(80);
  const pick = async name => {
    const row = Array.from(document.querySelectorAll('#people-list > *')).find(r => r.textContent.includes(name));
    if (!row) throw Error('no People row for ' + name + ': ' + Array.from(document.querySelectorAll('#people-list > *')).map(r => r.textContent.trim()).join(' | '));
    row.click();
    await wait(80);
  };

  await pick('Lydia');
  const img = art.querySelector('.hearth-place-crop__map');
  check(!figure.hidden && !card.classList.contains('is-bare'), 'Lydia, outdoors: the picture shows');
  check(!!img && img.getAttribute('src') === 'art/landscape.svg', 'it is the world\'s own map picture');
  // x 20000 is 600 px across, y -10000 is 300 px down; at 1.6 screen px per map px the crop centres there.
  check(img.style.width === '1600px' && img.style.height === '800px' && img.style.transform === 'translate(-960px, -480px)', 'centred on where they are: ' + img.style.transform);
  check(!!art.querySelector('.hearth-place-crop__pin'), 'with a pin');
  check(inside.hidden && !getComputedStyle(art).backgroundImage.includes('location-'), 'no interior line; no stock picture behind');
  check(!showOnMap.hidden, 'Show on Map stays');

  await pick('Proventus');
  check(!figure.hidden && !inside.hidden && inside.textContent.trim() === 'Inside Dragonsreach', 'inside: the door\'s place, with the interior named under the picture');
  check(art.querySelector('.hearth-place-crop__map').style.transform === 'translate(-968px, -472px)', 'centred on the door out');

  await pick('The Messenger');
  check(figure.hidden && card.classList.contains('is-bare'), 'nowhere known: no picture box, the text takes the row');
  check(document.getElementById('person-location-name').textContent.trim() === 'Unknown location', '"Unknown location" stays');
  check(showOnMap.hidden, 'and Show on Map is hidden');

  await pick('Far Away');
  check(figure.hidden, 'a world DovahHub has no map of: no picture, never another world\'s');

  // The maps can come after People drew: the picture appears then.
  window.dovahhubSetMap({ markers: [], worlds: [] });
  await pick('Lydia');
  check(figure.hidden, 'no maps yet: no picture');
  window.dovahhubSetMap({ markers: [{ name: 'Whiterun', x: 20000, y: -10000, world: world.id, type: 1, known: true, hold: 'Whiterun Hold' }], worlds: [world] });
  check(await until(() => !figure.hidden), 'the maps arrive: the picture shows without choosing again');

  // The Map's location details: the same crop for a place, no picture for none.
  document.querySelector('.hearth-route-tab[data-route="map"]').click();
  await wait(150);
  const row = Array.from(document.querySelectorAll('#location-list button, #location-list [role="button"], #location-list .hearth-list-row')).find(r => r.textContent.includes('Whiterun'));
  if (row) row.click();
  await wait(80);
  const locationArt = document.getElementById('location-art');
  check(!locationArt.hidden && !!locationArt.querySelector('.hearth-place-crop__map') && !!locationArt.querySelector('.hearth-place-crop__pin'), 'a Map location: its own crop with a pin');
  check(!/location-(city|town|other|camp|dungeon|fortress|settlement)\.svg/.test(document.documentElement.innerHTML), 'no stock location picture anywhere on the page');
  return checks;
};
