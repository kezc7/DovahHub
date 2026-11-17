// node tests/module-host-browser-check.js --check tests/loadouts-browser-check.js [screenshot.png]
// DHUB-91/92: Wardrobe > Loadouts. The third chip shows the list and the editor in place of the player's outfits; a
// list row equips; Save what I'm holding sends the name; the editor's pickers send tokens for changed parts and
// "same" for the rest (so a missing part is kept), the outfit, Temporary and the key; Delete asks first. Simulated
// native; never Skyrim proof.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (predicate, what) => { for (let i = 0; i < 150; ++i) { if (predicate()) return; await wait(30); } throw new Error('Timed out: ' + what); };
  const sent = [];
  const part = (kind, name, extra) => Object.assign({ kind: kind, name: name, present: true }, extra || {});
  let data = {
    available: true, epoch: 7, choicesVersion: 3, working: false, last: 1, cycleKey: { device: 'keyboard', code: 38, name: 'L' },
    outfits: [{ id: 4, name: 'Battlemage robes' }],
    held: [part('item', 'Steel Sword'), part('spell', 'Fireball'), { kind: 'empty', present: true }, part('shout', 'Become Ethereal')],
    loadouts: [
      { id: 1, name: 'Battlemage', outfit: 4, outfitName: 'Battlemage robes', temporary: false, key: { device: 'keyboard', code: 2, name: '1' },
        parts: [part('item', 'Steel Sword'), part('spell', 'Fireball'), { kind: 'keep', present: true }, part('shout', 'Become Ethereal', { present: false })] },
      { id: 2, name: 'Archer', outfit: 0, outfitName: '', temporary: true, key: null,
        parts: [part('item', 'Ancient Nord Bow', { twoHanded: true }), { kind: 'keep', present: true }, { kind: 'best', present: true }, { kind: 'keep', present: true }] }],
    choices: { right: [{ token: 0, name: 'Steel Sword', kind: 'weapon' }, { token: 1, name: 'Fireball', kind: 'spell' }], left: [{ token: 2, name: 'Steel Shield', kind: 'shield' }, { token: 3, name: 'Torch', kind: 'torch' }],
      ammo: [{ token: 4, name: 'Steel Arrow', kind: 'arrow' }], voice: [{ token: 5, name: 'Unrelenting Force', kind: 'shout' }] }
  };
  window.dovahhubLoadoutsGet = () => setTimeout(() => window.dovahhubSetLoadouts(JSON.parse(JSON.stringify(data))), 10);
  window.dovahhubLoadoutChange = raw => { const request = JSON.parse(raw); sent.push(request); setTimeout(() => window.dovahhubLoadoutResult({ ok: true, message: 'Saved with this character. Save your game to keep it.' }), 10); };

  document.querySelector('.hearth-route-tab[data-route="wardrobe"]').click();
  await wait(100);
  const chip = document.getElementById('wardrobe-mode-loadouts');
  verify(chip && !chip.hidden, 'Wardrobe has a third chip, Loadouts');
  chip.click();
  await until(() => document.querySelectorAll('#loadout-list .wf-loadout-row').length === 2, 'the list');
  verify(!document.getElementById('loadout-library').hidden && document.getElementById('player-outfit-library').offsetParent === null, 'Loadouts shows its list in place of Your outfits');
  verify(chip.classList.contains('is-selected') && !document.getElementById('wardrobe-mode-player').classList.contains('is-selected'), 'only the Loadouts chip is selected');
  const rows = Array.from(document.querySelectorAll('#loadout-list .wf-loadout-row'));
  verify(rows[0].querySelector('.hearth-keycap').textContent === '1' && rows[1].querySelector('.hearth-keycap').textContent === '—', 'each row shows its key, or none');
  verify(/Steel Sword .* Fireball .* Become Ethereal .* Battlemage robes/.test(rows[0].querySelector('small').textContent) && /1 not carried/.test(rows[0].querySelector('small').textContent), 'a row sums up its parts, its outfit and what is missing');
  verify(/puts back the last one when I sheathe/.test(rows[1].querySelector('small').textContent), 'a temporary loadout says so');
  rows[0].querySelector('button').click();
  await until(() => sent.length === 1, 'equip');
  verify(sent[0].action === 'equip' && sent[0].id === 1 && sent[0].epoch === 7, 'Equip sends the loadout and the save it belongs to');

  await wait(60);  // the equip's reply
  document.getElementById('loadout-capture').click();
  verify(sent.length === 1 && /Name the loadout/.test(document.getElementById('loadout-status').textContent), 'Save what I\'m holding needs a name');
  document.getElementById('loadout-capture-name').value = 'Spellsword';
  document.getElementById('loadout-capture').click();
  await until(() => sent.length === 2, 'capture');
  await wait(60);  // its reply
  verify(sent[1].action === 'capture' && sent[1].name === 'Spellsword', 'Save what I\'m holding sends the name');

  // Edit: change the left hand to a shield, keep the rest as it is (the missing shout too).
  rows[0].querySelectorAll('button')[1].click();
  await until(() => !document.getElementById('loadout-fields').hidden, 'the editor');
  const parts = () => Array.from(document.querySelectorAll('#loadout-parts .wf-loadout-part'));
  verify(parts().length === 5 && parts()[3].classList.contains('is-missing') && /kept, and skipped/.test(parts()[3].textContent), 'the editor shows each part; a missing one greyed and kept');
  verify(document.querySelector('#loadout-parts [data-choice]').value === '4', 'the outfit picker shows its outfit');
  parts()[1].querySelector('button').click();
  await until(() => document.querySelector('.wf-loadout-picker'), 'the picker');
  const pickerRows = () => Array.from(document.querySelectorAll('.wf-loadout-picker .wf-wardrobe-item'));
  verify(pickerRows().some(r => /Leave as is/.test(r.textContent)) && pickerRows().some(r => /Empty hand/.test(r.textContent)) && pickerRows().some(r => /Steel Shield/.test(r.textContent)), 'the left hand picker offers leave as is, empty, and what can go in it');
  const searchBox = document.querySelector('.wf-loadout-picker input');
  searchBox.value = 'torch';
  searchBox.dispatchEvent(new Event('input'));
  verify(pickerRows().filter(r => /Torch|Shield/.test(r.textContent)).length === 1, 'the picker searches');
  searchBox.value = '';
  searchBox.dispatchEvent(new Event('input'));
  pickerRows().find(r => /Steel Shield/.test(r.textContent)).querySelector('button').click();
  verify(/Steel Shield/.test(parts()[1].textContent) && !document.querySelector('.wf-loadout-picker'), 'choosing closes the picker and shows the part');
  // The middle panel scrolls: "Using it" and the buttons are reachable, and an open picker is brought into view.
  const middle = document.querySelector('.wf-wardrobe-tab__edit');
  verify(getComputedStyle(middle).overflowY === 'auto', 'the middle panel scrolls');
  const savedHeight = middle.style.height;
  middle.style.height = '22rem';
  middle.style.maxHeight = '22rem';
  middle.scrollTop = middle.scrollHeight;
  const bottomButton = document.getElementById('loadout-cancel').getBoundingClientRect(), box = middle.getBoundingClientRect();
  verify(middle.scrollHeight > middle.clientHeight && bottomButton.bottom <= box.bottom + 1, 'in a short window the buttons under "Using it" scroll into reach');
  middle.scrollTop = 0;
  parts()[3].querySelector('button').click();
  await until(() => document.querySelector('.wf-loadout-picker'), 'the shout picker');
  await wait(60);
  const pick = document.querySelector('.wf-loadout-picker').getBoundingClientRect(), box2 = middle.getBoundingClientRect();
  verify(pick.top >= box2.top - 1 && pick.top < box2.bottom, 'an open picker is scrolled into view');
  parts()[3].querySelector('button').click();  // Close: the shout stays as it was
  await until(() => !document.querySelector('.wf-loadout-picker'), 'the picker closed');
  middle.style.height = savedHeight;
  middle.style.maxHeight = '';
  document.getElementById('loadout-temporary').click();
  verify(!document.getElementById('loadout-save').disabled, 'Save is ready');
  document.getElementById('loadout-save').click();
  await until(() => sent.length === 3, 'save');
  await wait(60);
  const save = sent[2];
  verify(save.action === 'save' && save.id === 1 && save.choicesVersion === 3 && save.outfit === 4 && save.temporary === true && save.key && save.key.code === 2, 'Save sends the id, the outfit, Temporary, the key and the list it chose from');
  verify(save.parts[0].kind === 'same' && save.parts[1].kind === 'token' && save.parts[1].token === 2 && save.parts[3].kind === 'same', 'only the changed part is a token; the missing shout is kept as it is');

  // A bow: the left hand is taken; ammo offers Best available.
  document.querySelectorAll('#loadout-list .wf-loadout-row')[1].querySelectorAll('button')[1].click();
  await until(() => document.getElementById('loadout-name').value === 'Archer', 'the second loadout');
  verify(/Taken by the right hand/.test(parts()[1].textContent) && parts()[1].querySelector('button').disabled, 'a bow takes the left hand');
  verify(/Best available/.test(parts()[2].textContent), 'ammo can be Best available');
  // Delete asks first.
  document.getElementById('loadout-delete').click();
  verify(sent.length === 3 && document.getElementById('loadout-delete').textContent === 'Sure?', 'Delete asks first');
  document.getElementById('loadout-delete').click();
  await until(() => sent.length === 4, 'remove');
  verify(sent[3].action === 'remove' && sent[3].id === 2, 'and then removes it');

  // Back to Your outfits: the player's own panels return.
  document.getElementById('wardrobe-mode-player').click();
  await wait(50);
  verify(document.getElementById('loadout-library').hidden && !document.getElementById('player-outfit-library').hidden, 'Your outfits shows its own panels again');
  document.getElementById('wardrobe-mode-loadouts').click();
  await wait(50);
  return checks;
};
