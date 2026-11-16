// node tests/module-host-browser-check.js --check tests/people-roles-browser-check.js
// DHUB-125: People's role filters and tags, quest people not yet met, the Roles block (what trainers teach, trading
// hours), a merchant's stock (look only: ingredients without effects), Find item, Track on map and the inventories
// setting. Simulated native only; the calls the page makes are recorded and answered here.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  await DovahHubI18n.setLanguage('en', false);
  window.dovahhubSetModules([]);
  window.dovahhubSetSettings({ modules: [], nativeItem3D: true, autoPortraits: false, peopleInventories: false });
  const calls = [];
  const record = name => raw => calls.push({ name, payload: JSON.parse(raw) });
  window.dovahhubGetPersonGoods = record('goods');
  window.dovahhubFindItem = record('find');
  window.dovahhubTrackPerson = record('track');
  window.dovahhubSetPeopleInventories = record('inventories');
  document.querySelector('.hearth-route-tab[data-route="people"]').click();
  await wait(100);
  const person = (id, name, roles, extra) => Object.assign({ id: 'Skyrim.esm|' + id, refId: parseInt(id, 16), name, race: 'Nord', location: 'Whiterun', hold: 'Whiterun Hold',
    factions: [], related: [], roles: Object.assign({ trainer: null, merchant: null, quests: [] }, roles) }, extra || {});
  const people = [
    person('1A01', 'Arcadia', { trainer: { skill: 'Alchemy', max: 75 }, merchant: { start: 8, end: 20 } }),
    person('1A02', 'Belethor', { merchant: { start: 0, end: 24 } }),
    person('1A03', 'Eorlund Gray-Mane', { trainer: { skill: 'Smithing', max: 90 }, merchant: { start: 8, end: 20 } }),
    person('1A04', 'Hulda', { innkeeper: true, merchant: { start: 0, end: 24 } }),
    person('1A05', 'Tonilia', { fence: true, merchant: { start: 0, end: 24 } }),
    person('1A06', 'Lydia', { marry: true }, { following: true }),
    person('1A07', 'Mjoll the Lioness', { marry: true }, { recruitable: true }),
    person('1A08', 'Farengar Secret-Fire', { quests: ['Bleak Falls Barrow'], merchant: { start: 8, end: 20 } }),
    person('1A09', 'Arvel the Swift', { quests: ['Bleak Falls Barrow'] }, { unmet: true, location: 'Bleak Falls Barrow' }),
    person('1A0A', 'Brenuin', {})];
  people.sort((a, b) => a.name.localeCompare(b.name));  // native sends them by name
  window.dovahhubSetPeople({ people, track: { plugin: true, tracking: 0, hidden: 0 } });
  await wait(120);
  const rail = document.getElementById('people-role-rail');
  const count = role => Number(rail.querySelector('[data-role-count="' + role + '"]').textContent);
  check(count('trainer') === 2 && count('merchant') === 6 && count('fence') === 1 && count('innkeeper') === 1, 'role counts: 2 trainers, 6 merchants, 1 fence, 1 innkeeper');
  check(count('follower') === 2 && count('marry') === 2 && count('quest') === 2, 'followers (with you or recruitable) 2, can marry 2, in a quest 2');
  const rows = () => Array.from(document.querySelectorAll('#people-list .hearth-companion-row'));
  const names = () => rows().map(r => r.querySelector('b').textContent);
  rail.querySelector('[data-role="trainer"]').click();
  await wait(60);
  check(names().join(',') === 'Arcadia,Eorlund Gray-Mane', 'Trainers lists the two trainers: ' + names().join(','));
  rail.querySelector('[data-role="trainer"]').click();
  await wait(60);
  check(rows().length === 10, 'a second press on the same role shows everyone again');
  rail.querySelector('[data-role="quest"]').click();
  await wait(60);
  check(names().join(',') === 'Arvel the Swift,Farengar Secret-Fire', 'In a quest lists the quest people, met or not: ' + names().join(','));
  const arvel = rows().find(r => r.textContent.includes('Arvel'));
  const tags = Array.from(arvel.querySelectorAll('.wf-person-tag')).map(t => t.textContent);
  check(tags.join(',') === 'Quest,Not met', 'Arvel is tagged Quest and Not met: ' + tags.join(','));
  arvel.click();
  await wait(80);
  const roleText = () => document.getElementById('person-roles').textContent;
  check(!document.getElementById('person-roles-block').hidden && roleText().includes('In a quest: Bleak Falls Barrow'), 'his Roles block names the quest');
  rail.querySelector('[data-role="quest"]').click();
  await wait(60);

  const pick = async name => {
    const row = rows().find(r => r.textContent.includes(name));
    if (!row) throw Error('no People row for ' + name);
    row.click();
    await wait(80);
  };
  await pick('Eorlund');
  check(roleText().includes('Trainer: Smithing') && roleText().includes('Up to Master (90)'), 'a trainer: the skill and the level, by the game\'s tiers');
  check(roleText().includes('Merchant') && roleText().includes('Trades from 08:00 to 20:00'), 'a merchant: their trading hours');
  await pick('Belethor');
  check(roleText().includes('Trades all day'), 'hours 0 to 24: all day');
  await pick('Brenuin');
  check(document.getElementById('person-roles-block').hidden, 'no role: no Roles block');
  const stockChip = document.querySelector('[data-person-view="stock"]'), inventoryChip = document.querySelector('[data-person-view="inventory"]');
  check(stockChip.hidden && inventoryChip.hidden, 'no Stock for someone who doesn\'t trade, no Inventory with the setting off');

  // A merchant's stock, look only.
  await pick('Arcadia');
  check(!stockChip.hidden, 'Stock for a merchant');
  stockChip.click();
  await wait(60);
  const ask = calls.filter(c => c.name === 'goods').pop();
  check(ask && ask.payload.refId === 0x1A01 && ask.payload.what === 'stock', 'Stock asks native for her stock');
  window.dovahhubPersonGoods({ refId: 0x1A01, what: 'stock', token: ask.payload.token, gold: 1200, start: 8, end: 20, items: [
    { name: 'Potion of Fortify Alteration', kind: 'potions', count: 2, value: 128, effects: ['Alteration spells last 40% longer for 60 seconds.'] },
    { name: 'Blue Mountain Flower', kind: 'ingredients', count: 6, value: 2, effects: [] },
    { name: 'Scroll of Fireball', kind: 'scrolls', count: 1, value: 315, effects: ['A fiery explosion.'] }] });
  await wait(60);
  const goods = document.getElementById('person-goods');
  check(!goods.hidden && document.querySelector('#person-detail-panel .hearth-companion-copy').classList.contains('is-goods'), 'the stock replaces the profile');
  check(goods.querySelectorAll('.wf-goods-item').length === 3 && goods.textContent.includes('Alteration spells last 40% longer'), 'three items, with the potion\'s effect');
  const flower = Array.from(goods.querySelectorAll('.wf-goods-item')).find(i => i.textContent.includes('Blue Mountain Flower'));
  check(!flower.querySelector('.wf-goods-effect') && goods.textContent.includes('Ingredients show no effects'), 'the ingredient shows no effects, and says why');
  check(document.getElementById('goods-head').textContent.includes('Look only') && document.getElementById('goods-head').textContent.includes('Gold: 1200'), 'look only, and her gold');
  goods.querySelector('[data-goods-kind="potions"]').click();
  await wait(40);
  check(goods.querySelectorAll('.wf-goods-item').length === 1, 'Potions shows one');
  window.dovahhubPersonGoods({ refId: 0x1A01, what: 'stock', token: ask.payload.token - 1, items: [] });
  check(goods.querySelectorAll('.wf-goods-item').length === 1, 'an old reply is ignored');
  await pick('Brenuin');
  check(goods.hidden && document.querySelector('[data-person-view="profile"]').classList.contains('is-selected'), 'someone without stock goes back to the profile');

  // People inventories: off, then on in Settings.
  window.dovahhubSetSettings({ modules: [], nativeItem3D: true, autoPortraits: false, peopleInventories: true });
  await wait(40);
  check(!inventoryChip.hidden && !document.getElementById('find-item-inventories-row').hidden, 'with the setting on: Inventory on the person and the Find item box');
  await pick('Arvel');
  check(inventoryChip.hidden, 'but not for someone not yet met');
  window.dovahhubSetSettings({ modules: [], nativeItem3D: true, autoPortraits: false, peopleInventories: false });
  await wait(40);

  // Find item.
  document.querySelector('[data-people-mode="find"]').click();
  await wait(40);
  check(!document.getElementById('people-find').hidden && document.getElementById('people-list').hidden && document.getElementById('people-role-rail').hidden,
    'Find item replaces the list and the filters');
  const input = document.getElementById('find-item-search');
  input.value = 'fortify alteration';
  input.dispatchEvent(new Event('input'));
  await wait(450);
  const find = calls.filter(c => c.name === 'find').pop();
  check(find && find.payload.query === 'fortify alteration' && find.payload.inventories === false, 'it asks native, without inventories while the setting is off');
  window.dovahhubFoundItems({ token: find.payload.token, merchants: 6, people: 0, inventories: false, items: [
    { name: 'Potion of Fortify Alteration', kind: 'potions', effects: ['Alteration spells last 40% longer for 60 seconds.'],
      who: [{ id: 'Skyrim.esm|1A01', refId: 0x1A01, name: 'Arcadia', where: 'Arcadia’s Cauldron, Whiterun', count: 2, value: 128, source: 'stock' }] }] });
  await wait(40);
  check(document.getElementById('find-item-status').textContent.includes('1 items') && document.getElementById('find-item-status').textContent.includes('across the 6 merchants'),
    'the status counts what was found and where');
  const who = document.querySelector('#find-item-results .wf-find-who');
  check(!!who && who.textContent.includes('Arcadia') && who.textContent.includes('128 gold'), 'who has it, where, and its value');
  who.click();
  await wait(100);
  check(document.getElementById('people-find').hidden && document.getElementById('person-name').textContent.includes('ARCADIA'), 'pressing it shows that person');

  // Track on map.
  await pick('Lydia');
  const track = document.getElementById('person-track'), stop = document.getElementById('person-track-stop'), note = document.getElementById('person-track-note');
  check(!track.hidden && stop.hidden, 'Track on map, nothing tracked yet');
  track.click();
  const t = calls.filter(c => c.name === 'track').pop();
  check(t && t.payload.refId === 0x1A06 && t.payload.text === 'Find Lydia', 'Track asks native, with the objective text in the page\'s language');
  window.dovahhubTrackState({ plugin: true, tracking: 0x1A06, id: 'Skyrim.esm|1A06', name: 'Lydia', hidden: 3, outcome: 'tracking' });
  check(track.hidden && !stop.hidden && note.textContent.includes('Other quests’ markers are hidden'), 'tracking: Stop tracking, and the note says other markers are hidden');
  await pick('Hulda');
  check(!track.hidden && !stop.hidden && note.textContent.includes('tracking Lydia'), 'on someone else: track them instead, or stop; it says who is tracked');
  stop.click();
  check(calls.filter(c => c.name === 'track').pop().payload.stop === true, 'Stop tracking asks native to stop');
  // The tracked person on DovahHub's own Map, where People last saw them, and only on that world.
  const lydia = people.find(p => p.name === 'Lydia');
  lydia.place = { world: 'Skyrim.esm|0x3C', x: 100, y: 200, inside: '', from: 'here' };
  window.dovahhubSetPeople({ people, track: { plugin: true, tracking: 0x1A06, id: 'Skyrim.esm|1A06', name: 'Lydia', hidden: 3 } });
  await wait(60);
  const drawn = [];
  const host = { appendChild: n => drawn.push(n) };
  const helpers = { pin: (x, y, icon, cls, title) => ({ x, y, icon, cls, title: String(title) }) };
  window.dovahhubAtlasDrawExtra(host, { world: 'Skyrim.esm|0x3C' }, helpers);
  check(drawn.length === 1 && drawn[0].x === 100 && drawn[0].cls.includes('tracked') && drawn[0].title === 'Tracking: Lydia', 'the Map gets a pin for the tracked person');
  window.dovahhubAtlasDrawExtra(host, { world: 'Dragonborn.esm|0x1' }, helpers);
  check(drawn.length === 1, 'but not on another world');
  window.dovahhubTrackState({ plugin: false, tracking: 0, hidden: 0, outcome: 'plugin' });
  check(note.textContent.includes('DovahHub.esp isn’t active') && track.disabled, 'without DovahHub.esp: it says so, and Track is off');
  return checks;
};
