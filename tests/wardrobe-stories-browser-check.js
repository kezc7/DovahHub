// node tests/module-host-browser-check.js --check tests/wardrobe-stories-browser-check.js
// DHUB-116 to DHUB-120 on the Wardrobe tab's Companions view: six rows with Random and Another, the help, the
// Wardrobe settings, the people nearby by relationship with the reason one can't be dressed, Save what they wear,
// giving a follower the player's own pieces, and Restore with its three answers. Simulated native only: the
// page's calls are recorded, and native's replies are pushed as the game would.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const calls = [];
  ['dovahhubWardrobeGet', 'dovahhubWardrobeAssign', 'dovahhubWardrobeSituation', 'dovahhubWardrobeRandom', 'dovahhubWardrobeReroll',
   'dovahhubWardrobeSettings', 'dovahhubWardrobeSaveWorn', 'dovahhubWardrobeMovable', 'dovahhubWardrobeMove', 'dovahhubWardrobeRestore',
   'dovahhubPlayerOutfitsGet', 'dovahhubWardrobeCancel'].forEach(name => { window[name] = raw => calls.push({ name, payload: JSON.parse(raw || '{}') }); });
  const last = name => calls.filter(c => c.name === name).pop();
  const text = el => (el ? el.textContent : '').replace(/\s+/g, ' ').trim();

  await DovahHubI18n.setLanguage('en', false);
  const lydia = { id: 'Skyrim.esm|A2C94', name: 'Lydia', refId: 0xA2C94, loaded: true, following: true };
  window.dovahhubSetCompanions({ companions: [lydia] });
  const outfits = [
    { id: 1, name: 'Housecarl steel', items: [{ key: 'Skyrim.esm|12E49', name: 'Steel Armor' }] },
    { id: 2, name: 'Market day', items: [] }, { id: 3, name: 'Blue tunic', items: [] },
    { id: 4, name: 'Court finery', items: [] }, { id: 5, name: 'Fur and hood', items: [] }];
  const state = (extra) => Object.assign({
    outfits, assignments: { [lydia.id]: 1 }, situations: { [lydia.id]: [0, 2, 0, 0, 0, 5] },
    random: { [lydia.id]: { town: [2, 3] } }, worn: { [lydia.id]: { situation: 'town', id: 3 } }, moved: { [lydia.id]: ['Ebony Gauntlets'] },
    wigs: {}, hair: {}, natural: {},
    settings: { emptySlots: 'noHeadgear', followers: 'full', friends: 'save', others: 'off', keepFavourites: true },
    people: [Object.assign({ group: 'followers', access: 'full', why: '' }, lydia),
      { id: 'Skyrim.esm|13BAB', refId: 0x13BAB, name: 'Ysolda', group: 'friends', access: 'save', why: 'Friends are Save only in the Wardrobe settings: save what they wear, but not change it.' },
      { id: 'Skyrim.esm|1A66A', refId: 0x1A66A, name: 'Heimskr', group: 'others', access: 'off', why: 'Dressing people who aren\'t your friends is off in the Wardrobe settings.' }]
  }, extra || {});
  document.querySelector('.hearth-route-tab[data-route="wardrobe"]').click();
  await wait(150);
  document.getElementById('wardrobe-mode-companions').click();
  window.dovahhubSetWardrobe(state());
  await wait(100);
  const who = document.getElementById('wardrobe-try-who');
  who.value = lydia.id;
  who.dispatchEvent(new Event('change'));
  await wait(100);

  // DHUB-116: six rows, in order; Castle falls back to Town; Random's chips; Another only on the row that decides now.
  const rows = Array.from(document.querySelectorAll('#companion-wardrobe-slots .wf-wardrobe-slot'));
  check(rows.map(r => text(r.firstChild).replace(/now|in a fight/i, '').trim()).join(',') === 'Everyday,Town,Castle,Home,Cold,Bed', 'six rows: Everyday, Town, Castle, Home, Cold, Bed');
  const row = key => rows.find(r => r.querySelector('[data-slot^="' + key + '"]'));
  check(text(row('castle').querySelector('[data-choice] option')) === 'Same as town (Random)', 'Castle with no outfit of its own: same as town, which is Random here');
  check(row('castle').querySelector('[data-choice]').value === '0' && row('cold').querySelector('[data-choice]').value === '5', 'the saved slots read back: Castle falls back, Cold has its outfit');
  check(row('town').querySelectorAll('.wf-wardrobe-chip').length === 2 && text(row('town')).includes('Market day') && text(row('town')).includes('Blue tunic'), 'Town is Random over two outfits');
  check(row('town').classList.contains('is-now') && !row('town').querySelector('.wf-wardrobe-reroll').hidden, 'Town decides now, and Another shows there');
  check(rows.filter(r => r !== row('town')).every(r => r.querySelector('.wf-wardrobe-reroll').hidden), 'and nowhere else');
  row('town').querySelector('.wf-wardrobe-reroll').click();
  check(last('dovahhubWardrobeReroll') && last('dovahhubWardrobeReroll').payload.refId === lydia.refId, 'Another asks native to pick again');
  row('town').querySelector('.wf-wardrobe-chip__remove').click();
  check(JSON.stringify(last('dovahhubWardrobeRandom').payload) === JSON.stringify({ refId: lydia.refId, situation: 'town', ids: [3] }), 'taking an outfit out of Random sends the rest');
  const add = row('town').querySelector('.wf-wardrobe-chip__add');
  add.value = '4';
  add.dispatchEvent(new Event('change'));
  check(JSON.stringify(last('dovahhubWardrobeRandom').payload.ids) === '[2,3,4]', 'Add puts another outfit in the pool');
  const randomCold = row('cold').querySelector('.wf-wardrobe-slot__random input');
  randomCold.checked = true;
  randomCold.dispatchEvent(new Event('change'));
  check(JSON.stringify(last('dovahhubWardrobeRandom').payload) === JSON.stringify({ refId: lydia.refId, situation: 'cold', ids: [5] }), 'Random on starts from the row\'s own outfit');
  const randomEveryday = row('everyday').querySelector('.wf-wardrobe-slot__random input');
  randomEveryday.checked = true;
  randomEveryday.dispatchEvent(new Event('change'));
  check(last('dovahhubWardrobeRandom').payload.situation === 'adventuring', 'Everyday\'s Random is the adventuring slot');
  const castleSelect = row('castle').querySelector('[data-choice]');
  castleSelect.value = '4';
  castleSelect.dispatchEvent(new Event('change'));
  check(JSON.stringify(last('dovahhubWardrobeSituation').payload) === JSON.stringify({ refId: lydia.refId, situation: 'castle', id: 4 }), 'choosing Castle\'s outfit saves the castle slot');
  const help = text(document.querySelector('#wardrobe-when .wf-wardrobe-more'));
  check(help.includes('In a fight Lydia always wears the Everyday outfit.') && help.includes('Bed, Castle, Home, Town, Cold, then Everyday'), 'the help says fights and the order');
  check(help.includes('Lydia has 1 of your pieces: Ebony Gauntlets.'), 'the player\'s pieces they have are listed');
  check(text(document.querySelector('.wf-wardrobe-list')).includes('Lydia (town, Random)'), 'the outfit list says who wears it where, Random included');

  // A fight: Everyday is marked, with no Another.
  window.dovahhubSetWardrobe(state({ worn: { [lydia.id]: { situation: 'combat', id: 1 } } }));
  await wait(50);
  const fightRows = Array.from(document.querySelectorAll('#companion-wardrobe-slots .wf-wardrobe-slot'));
  check(fightRows[0].classList.contains('is-now') && text(fightRows[0].firstChild).includes('in a fight') && fightRows.every(r => r.querySelector('.wf-wardrobe-reroll').hidden), 'in a fight Everyday is marked, Another hidden');
  check(text(document.getElementById('wardrobe-try-wearing')).includes('in a fight'), 'the wearing line says so');
  window.dovahhubSetWardrobe(state());
  await wait(50);

  // DHUB-117, 119, 120: the settings.
  document.getElementById('wardrobe-settings-open').click();
  await wait(50);
  const settings = document.querySelector('.wf-wardrobe-settings');
  check(!settings.hidden && document.getElementById('wardrobe-when').hidden, 'Wardrobe settings take the middle column');
  const setting = key => settings.querySelector('[data-setting="' + key + '"]');
  check(setting('emptySlots').value === 'noHeadgear' && setting('followers').value === 'full' && setting('friends').value === 'save' && setting('others').value === 'off', 'the settings read back');
  check(Array.from(setting('emptySlots').options).map(o => o.textContent).join('|') === 'Everything but headgear|Everything|Outfit only', 'three empty-slot choices');
  setting('emptySlots').value = 'outfit';
  setting('emptySlots').dispatchEvent(new Event('change'));
  check(JSON.stringify(last('dovahhubWardrobeSettings').payload) === '{"emptySlots":"outfit"}', 'a change sends just that setting');
  setting('others').value = 'save';
  setting('others').dispatchEvent(new Event('change'));
  check(JSON.stringify(last('dovahhubWardrobeSettings').payload) === '{"others":"save"}', 'who can be dressed sends its group');
  const keep = settings.querySelector('.wf-family-check input');
  check(keep.checked, 'favourites stay with the player by default');
  keep.checked = false;
  keep.dispatchEvent(new Event('change'));
  check(JSON.stringify(last('dovahhubWardrobeSettings').payload) === '{"keepFavourites":false}', 'the favourites guard is sent');
  check(text(settings).includes('Shields are never taken off.') && text(settings).includes('Children can never be dressed'), 'the settings explain themselves');
  Array.from(settings.querySelectorAll('button')).find(b => text(b) === 'Done').click();
  await wait(50);
  check(settings.hidden && !document.getElementById('wardrobe-when').hidden, 'Done goes back to the rows');

  // DHUB-120: the player's pieces.
  document.getElementById('wardrobe-pieces-open').click();
  await wait(50);
  check(last('dovahhubWardrobeMovable') && last('dovahhubWardrobeMovable').payload.refId === lydia.refId, 'the pieces list asks native');
  window.dovahhubWardrobeMovableList({ refId: lydia.refId, why: '', pieces: [
    { key: 'Skyrim.esm|1B39F', enchant: '', temper: 1600, name: 'Ebony Gauntlets', enchanted: false, favourite: false, worn: false, offer: true, why: '' },
    { key: 'Skyrim.esm|12E4D', enchant: 'Skyrim.esm|10EB7', temper: 0, name: 'Iron Helmet of Waning Frost', enchanted: true, favourite: false, worn: false, offer: true, why: '' },
    { key: 'Skyrim.esm|13955', enchant: '', temper: 0, name: 'Steel Boots', enchanted: false, favourite: false, worn: true, offer: false, why: 'You\'re wearing it.' }] });
  await wait(50);
  const pieces = Array.from(document.querySelectorAll('.wf-wardrobe-pieces .wf-wardrobe-piece'));
  check(pieces.length === 3 && pieces[2].classList.contains('is-off') && pieces[2].querySelector('input').disabled && text(pieces[2]).includes('You\'re wearing it.'), 'three pieces; the worn one can\'t be picked, and says why');
  check(text(pieces[0]).includes('tempered') && text(pieces[1]).includes('enchanted'), 'tempering and enchantments show');
  const give = Array.from(document.querySelectorAll('.wf-wardrobe-pieces button')).find(b => text(b).startsWith('Give'));
  check(give.disabled, 'nothing picked: Give waits');
  pieces[1].querySelector('input').checked = true;
  pieces[1].querySelector('input').dispatchEvent(new Event('change'));
  check(!give.disabled && text(give) === 'Give Lydia 1 pieces', 'Give says how many');
  give.click();
  check(JSON.stringify(last('dovahhubWardrobeMove').payload) === JSON.stringify({ refId: lydia.refId, pieces: [{ key: 'Skyrim.esm|12E4D', enchant: 'Skyrim.esm|10EB7', temper: 0 }] }), 'the picked piece goes to native by what it is');
  await wait(50);

  // Restore: with the player's pieces, three answers.
  document.getElementById('wardrobe-restore').click();
  await wait(50);
  const dialog = document.querySelector('.wf-module-confirm');
  const answers = Array.from(dialog.querySelectorAll('button')).map(text);
  check(answers.join('|') === 'Give them back to me|Leave them with Lydia|Cancel', 'Restore asks: give them back, leave them, or cancel');
  Array.from(dialog.querySelectorAll('button'))[1].click();
  await wait(50);
  check(JSON.stringify(last('dovahhubWardrobeRestore').payload) === JSON.stringify({ refId: lydia.refId, giveBack: false }), 'Leave them sends giveBack false');
  document.getElementById('wardrobe-restore').click();
  await wait(50);
  Array.from(document.querySelectorAll('.wf-module-confirm button'))[0].click();
  await wait(50);
  check(last('dovahhubWardrobeRestore').payload.giveBack === true, 'Give them back sends giveBack true');
  const before = calls.filter(c => c.name === 'dovahhubWardrobeRestore').length;
  document.getElementById('wardrobe-restore').click();
  await wait(50);
  Array.from(document.querySelectorAll('.wf-module-confirm button')).pop().click();
  await wait(50);
  check(calls.filter(c => c.name === 'dovahhubWardrobeRestore').length === before, 'Cancel sends nothing');

  // DHUB-119: the Who list by relationship; a friend at Save only shows why, with Save what they wear.
  const groups = Array.from(who.querySelectorAll('optgroup')).map(g => g.label);
  check(groups.join('|') === 'Followers and your spouse|Friends', 'the Who list groups the party, then friends (Everyone else is Off here)');
  check(!Array.from(who.options).some(o => o.value === 'Skyrim.esm|1A66A'), 'someone whose group is Off isn\'t listed');
  check(text(who.querySelector('option[value="Skyrim.esm|13BAB"]')).includes('Save only'), 'a friend at Save only says so');
  who.value = 'Skyrim.esm|13BAB';
  who.dispatchEvent(new Event('change'));
  await wait(50);
  const reason = document.querySelector('#wardrobe-when .wf-wardrobe-reason');
  check(!reason.hidden && text(reason).startsWith('Friends are Save only'), 'the reason shows');
  check(Array.from(document.querySelectorAll('#companion-wardrobe-slots [data-choice], #companion-wardrobe-slots input')).every(e => e.disabled), 'every row is locked');
  check(document.getElementById('wardrobe-restore').disabled && document.getElementById('wardrobe-pieces-open').disabled, 'Restore and pieces are locked');
  const saveWorn = document.getElementById('wardrobe-save-worn');
  check(!saveWorn.hidden && !saveWorn.disabled, 'Save what they wear is offered');
  saveWorn.click();
  check(last('dovahhubWardrobeSaveWorn').payload.refId === 0x13BAB, 'and asks native for that person');
  return checks;
};
