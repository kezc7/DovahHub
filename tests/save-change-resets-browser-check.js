// node tests/module-host-browser-check.js --check tests/save-change-resets-browser-check.js
// DHUB-260: a save change clears what the last save left on these pages, before the next save's data comes: Loadouts'
// list and draft, the Museum's list, Family's editor, Homes' note (and a late Add or result from the last save), and
// Your Story's Markdown export. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (test, what) => { for (let i = 0; i < 150; ++i) { if (test()) return; await wait(20); } throw Error('timed out: ' + what); };
  const change = () => window.dovahhubSaveChanging(window.dovahhubSaveEpoch + 1);
  await DovahHubI18n.setLanguage('en', false);

  // Loadouts: the last save's list goes, and with it any draft.
  const loadouts = { available: true, epoch: 7, choicesVersion: 1, working: false, last: 0, cycleKey: null, outfits: [], held: [],
    loadouts: [{ id: 1, name: 'Battlemage', outfit: 0, outfitName: '', temporary: false, key: null, parts: [{ kind: 'keep', present: true }] }],
    choices: { right: [], left: [], ammo: [], voice: [] } };
  window.dovahhubLoadoutsGet = () => {};
  document.querySelector('.hearth-route-tab[data-route="wardrobe"]').click();
  await wait(50);
  document.getElementById('wardrobe-mode-loadouts').click();
  window.dovahhubSetLoadouts(JSON.parse(JSON.stringify(loadouts)));
  await until(() => document.querySelectorAll('#loadout-list .wf-loadout-row').length === 1, 'the loadout list');
  change();
  check(document.querySelectorAll('#loadout-list .wf-loadout-row').length === 0, 'Loadouts: the last save\'s list is gone');

  // Museum: the last save's items go; entering the tab asks again.
  const asked = [];
  window.dovahhubGetMuseum = raw => asked.push(raw);
  window.dovahhubSetSettings({ modules: [], museumTab: true, museumAvailable: true });
  window.dovahhubSetMuseum({ available: true, items: [{ id: '0x1', name: 'Amulet of Talos', state: 'displayed' }] });
  check(/^1 /.test(document.getElementById('museum-count').textContent), 'the museum has one item: ' + document.getElementById('museum-count').textContent);
  change();
  check(document.getElementById('museum-count').textContent === '' && document.getElementById('museum-figure').textContent === '\u2014' &&
    !document.getElementById('museum-list').textContent.includes('Amulet of Talos'), 'Museum: the last save\'s items are gone');
  document.getElementById('museum-tab').click();
  check(asked.length >= 1, 'entering the tab asks native again');

  // Family: the editor of the last save closes.
  window.dovahhubFamilyReset();
  check(document.getElementById('family-editor').hidden && !document.getElementById('family-save').disabled, 'Family: the editor is closed and Save is free');

  // Homes: an Add answered after the save changed does nothing, and the last save's note and late result go.
  const actions = [];
  window.dovahhubHomesAction = raw => actions.push(JSON.parse(raw));
  window.dovahhubGetHomes = () => {};
  let answer = null;
  const realConfirm = window.dovahhubConfirm;
  window.dovahhubConfirm = () => new Promise(resolve => { answer = resolve; });
  try {
    document.querySelector('.hearth-route-tab[data-route="homes"]').click();
    await wait(20);
    window.dovahhubSetHomes({ available: true, epoch: 3, homes: [], hidden: [], currentCandidate: { name: 'Breezehome', key: 'home:1' } });
    window.dovahhubHomesEnter();
    const add = document.querySelector('#homes-side button');
    check(!!add, 'Homes offers to add the home you stand in: ' + document.getElementById('homes-side').textContent);
    add.click();
    await until(() => answer, 'the question');
    change();
    window.dovahhubSetHomes({ available: true, epoch: 4, homes: [], hidden: [], currentCandidate: null });
    answer(true); await wait(20);
    check(actions.length === 0, 'Homes: a yes from the last save adds nothing: ' + JSON.stringify(actions));
    window.dovahhubHomesResult({ ok: true, message: 'Homes list updated. Save your game to keep this choice.', epoch: 3 });
    check(!/Homes list updated/.test(document.getElementById('homes-side').textContent), 'Homes: the last save\'s late result is not shown');
  } finally {
    window.dovahhubConfirm = realConfirm;
  }

  // Your Story: an export asked for in the last save is never written in the next.
  const story = await fetch('story.js').then(r => r.text());
  check(/if \(switched\) \{ exportText = '';/.test(story) && /dovahhubStoryClosed = function \(\) \{[^}]*exportText = '';/.test(story), 'Your Story: the export waiting is dropped');
  return checks;
};
