// node tests/module-host-browser-check.js --check tests/relationships-ranks-browser-check.js
// DHUB-127: an OStim encounter never puts anyone in Lovers; Lovers come from the game's rank (a spouse is sent as a Lover)
// or the player's choice. DHUB-128: a new custom rank starts empty, moves nobody and keeps every game rank, from the
// Rank order dialog and from a person's rank picker. DHUB-129: Stock shows no "<Missing Name>" entry and no price it
// can't read. Simulated native only; the calls the page makes are recorded.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  await DovahHubI18n.setLanguage('en', false);
  window.dovahhubSetModules([]);
  window.dovahhubSetSettings({ modules: [], nativeItem3D: true, autoPortraits: false });
  const calls = [];
  window.dovahhubSetPersonPrefs = raw => calls.push({ name: 'prefs', payload: JSON.parse(raw) });
  window.dovahhubSetCustomRanks = raw => calls.push({ name: 'ranks', payload: JSON.parse(raw) });
  const goods = [];
  window.dovahhubGetPersonGoods = raw => goods.push(JSON.parse(raw));
  const person = (id, name, relationship, extra) => Object.assign({ id: 'Skyrim.esm|' + id, refId: parseInt(id, 16), name, race: 'Nord', relationship,
    location: 'Whiterun', hold: 'Whiterun Hold', factions: [], related: [], roles: { trainer: null, merchant: null, quests: [] } }, extra || {});
  const people = [
    person('1A01', 'Adrianne Avenicci', 'Friend', { roles: { trainer: null, merchant: { start: 8, end: 20 }, quests: [] } }),
    person('13485', 'Delphine', 'Friend'),
    person('D6D', 'Hoth', 'Acquaintance', { encounters: 3 }),
    person('1A02', 'Ysolda', 'Lover'),
    person('1A03', 'Lydia', 'Lover', { following: true })];  // the spouse: native sends a spouse as a Lover
  window.dovahhubSetPeople({ people, customRanks: [], rankOrder: [] });
  document.querySelector('.hearth-route-tab[data-route="relationships"]').click();
  await wait(120);
  const rail = document.getElementById('relationship-filter-rail');
  const count = filter => Number(rail.querySelector('[data-count-for="' + filter + '"]').textContent);
  check(count('Lover') === 2, 'Lovers: the game\'s Lover and the spouse, 2 (not ' + count('Lover') + ')');
  rail.querySelector('[data-filter="Lover"]').click();
  await wait(60);
  const shown = () => document.getElementById('relationship-body').textContent;
  check(!shown().includes('Hoth') && shown().includes('Ysolda') && shown().includes('Lydia'), 'Hoth, with three encounters but Acquaintance, is not among the Lovers');
  rail.querySelector('[data-filter="other"]').click();
  await wait(60);
  check(shown().includes('Hoth'), 'he is on Relationships under Others, by his own rank');
  check(!calls.some(c => c.name === 'prefs'), 'nothing was saved for anyone just by looking');

  // A new rank from the Rank order dialog: empty, nobody moved, every game rank kept.
  document.getElementById('rank-order-open').click();
  await wait(60);
  document.getElementById('rank-order-name').value = 'Besties';
  document.getElementById('rank-order-add').click();
  await wait(80);
  const ranks = calls.filter(c => c.name === 'ranks').pop();
  const sent = ranks ? ranks.payload.names.split('\n') : [];
  check(sent[0] === 'Besties', 'Besties is made, at the top of the order');
  for (const rank of ['Lover', 'Ally', 'Confidant', 'Friend', 'Acquaintance', 'Rival', 'Foe', 'Enemy', 'Archnemesis']) check(sent.includes(rank), rank + ' is still in the order');
  check(!calls.some(c => c.name === 'prefs'), 'making a rank moved nobody');
  check(count('Besties') === 0 && count('Lover') === 2, 'Besties starts empty; Lovers keeps its 2');
  document.getElementById('rank-order-close').click();
  await wait(40);

  // A new rank from a person's rank picker on Relationships: still nobody moved, the person keeps their rank.
  rail.querySelector('[data-filter="all"]').click();
  await wait(60);
  const card = Array.from(document.querySelectorAll('#relationship-body [data-id], #relationship-body button')).find(c => c.textContent.includes('Delphine') && !c.textContent.includes('Hoth'));
  if (card) card.click();
  await wait(80);
  const rankButton = () => Array.from(document.querySelectorAll('[data-route-panel="relationships"] .wf-rank-select')).find(b => b.dataset.rankFor === 'Skyrim.esm|13485');
  let select = rankButton();
  check(!!select && select.tagName === 'BUTTON', 'Delphine\'s rank is a button that opens a list, not a <select>');
  const saves = () => calls.filter(c => c.name === 'prefs').length;
  // DHUB-128: nothing but an explicit choice saves a rank. The wheel over it, arrow keys, typed letters, [ and ],
  // re-selecting people, focus moving and re-renders: no save.
  select.focus();
  for (let i = 0; i < 6; ++i) select.dispatchEvent(new WheelEvent('wheel', { deltaY: i % 2 ? -120 : 120, bubbles: true, cancelable: true }));
  for (const key of ['ArrowDown', 'ArrowUp', 'ArrowLeft', 'ArrowRight', 'a', 'A', 'f', 'l', 'PageDown', 'End']) {
    select.dispatchEvent(new KeyboardEvent('keydown', { key, bubbles: true, cancelable: true }));
    select.dispatchEvent(new KeyboardEvent('keyup', { key, bubbles: true, cancelable: true }));
  }
  for (const key of ['[', ']', '[', ']']) {
    document.dispatchEvent(new KeyboardEvent('keydown', { key, bubbles: true, cancelable: true }));
    await wait(40);
  }
  document.querySelector('.hearth-route-tab[data-route="relationships"]').click();
  await wait(60);
  for (const name of ['Hoth', 'Delphine', 'Ysolda', 'Delphine']) {
    const pick = Array.from(document.querySelectorAll('#relationship-body [data-id], #relationship-body button')).find(c => c.textContent.includes(name) && !c.classList.contains('wf-rank-select'));
    if (pick) pick.click();
    await wait(50);
  }
  window.dovahhubSetPeople({ people, customRanks: ['Besties'], rankOrder: ['Besties'] });
  await wait(80);
  select = rankButton();
  if (select) {
    select.focus();
    // A controller's stick and D-pad over it (the pad feeds as a standard gamepad).
    if (window.__dovahhubPad) {
      for (const mask of [0x0001, 0x0002, 0x0004, 0x0008, 0]) { window.__dovahhubPad(mask, 0, 0, 0, 0, 0, mask ? 32767 : 0); await wait(40); }
    }
  }
  check(saves() === 0, 'the wheel, arrow keys, letters, [ ], re-selecting people, a re-render and the pad saved nothing (' + saves() + ' saves)');
  // Opening the list and closing it without a choice saves nothing either.
  select = rankButton();
  select.click();
  await wait(40);
  check(!!document.querySelector('.wf-rank-menu'), 'pressing it opens the list');
  window.dispatchEvent(new KeyboardEvent('keydown', { key: 'ArrowDown', bubbles: true, cancelable: true }));
  window.dispatchEvent(new KeyboardEvent('keydown', { key: 'ArrowDown', bubbles: true, cancelable: true }));
  window.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true, cancelable: true }));
  await wait(40);
  check(!document.querySelector('.wf-rank-menu') && saves() === 0, 'arrows move in the open list, Escape closes it: no save');
  // An explicit choice saves, once, and says it came from a click.
  rankButton().click();
  await wait(40);
  const ally = Array.from(document.querySelectorAll('.wf-rank-menu .wf-select-option')).find(o => o.dataset.rankValue === 'Ally');
  ally.dispatchEvent(new PointerEvent('pointerdown', { bubbles: true }));  // a real mouse click starts with a press
  ally.dispatchEvent(new MouseEvent('click', { bubbles: true }));
  await wait(60);
  const chosen = calls.filter(c => c.name === 'prefs');
  check(chosen.length === 1 && chosen[0].payload.rank === 'Ally' && chosen[0].payload.id === 'Skyrim.esm|13485', 'choosing Ally saves it, once');
  check(chosen[0].payload.source === 'click', 'the save says it came from a click (' + chosen[0].payload.source + ')');
  calls.length = 0;
  window.dovahhubSetPeople({ people, customRanks: ['Besties'], rankOrder: ['Besties'] });
  await wait(80);
  // New rank... from the list: the form, and a new rank that moves nobody.
  rankButton().click();
  await wait(40);
  Array.from(document.querySelectorAll('.wf-rank-menu .wf-select-option')).find(o => o.dataset.rankValue === '__new').click();
  await wait(40);
  const form = rankButton().closest('.wf-rank-picker').querySelector('.wf-rank-new');
  check(!form.hidden, 'New rank... opens the name box');
  form.querySelector('input').value = 'Old friends';
  form.querySelector('button').click();
  await wait(80);
  check(!calls.some(c => c.name === 'prefs'), 'making a rank from Delphine\'s picker did not move her into it');
  check(count('Friend') === 2 && count('Old friends') === 0, 'she is still a Friend, and the new rank is empty (Friends: ' + count('Friend') + ')');
  document.querySelector('.hearth-route-tab[data-route="people"]').click();
  await wait(80);
  const order = calls.filter(c => c.name === 'ranks').pop().payload.names.split('\n');
  check(order.includes('Old friends') && order.includes('Besties') && order.includes('Lover'), 'both new ranks are there, and Lover');

  // Stock: no "<Missing Name>" entry and no unreadable price.
  const adrianne = Array.from(document.querySelectorAll('#people-list .hearth-companion-row')).find(r => r.textContent.includes('Adrianne'));
  adrianne.click();
  await wait(80);
  document.querySelector('[data-person-view="stock"]').click();
  await wait(60);
  const ask = goods.pop();
  window.dovahhubPersonGoods({ refId: ask.refId, what: 'stock', token: ask.token, gold: 900, start: 8, end: 20, items: [
    { name: 'Iron Sword', kind: 'weapons', count: 2, value: 25, effects: [] },
    { name: 'Steel Ingot', kind: 'other', count: 5, value: null, effects: [] },
    { name: '<Missing Name>', kind: 'other', count: 1, value: -1, effects: [] }] });
  await wait(60);
  const items = Array.from(document.querySelectorAll('#goods-list .wf-goods-item')).map(i => i.textContent);
  check(items.length === 2 && !items.some(t => t.includes('Missing Name')), 'no "<Missing Name>" entry: ' + items.join(' | '));
  const ingot = items.find(t => t.includes('Steel Ingot'));
  check(!!ingot && !ingot.includes('gold') && !ingot.includes('-1'), 'an item with no price shows none, never -1');
  check(items.find(t => t.includes('Iron Sword')).includes('25 gold'), 'a priced item shows its price');
  return checks;
};
