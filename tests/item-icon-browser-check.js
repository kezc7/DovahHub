// node tests/module-host-browser-check.js --check tests/item-icon-browser-check.js [shot.png]
// DHUB-81: mod.itemIcon on a module page, with simulated native: the placeholder at once, DovahHub's own icon once
// native answers, one native call for many icons, each key asked once, a bad key never asked, a late answer for an
// element's old item ignored, and the placeholder kept without an icon or outside the game.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (predicate, what) => { for (let i = 0; i < 100; ++i) { if (predicate()) return; await wait(30); } throw new Error('Timed out: ' + what); };
  const asks = [];
  const known = { 'Skyrim.esm|0x12EB7': { category: 'Weapons', subtype: 'sword' }, 'Skyrim.esm|0x3EADE': { category: 'Ingredients', subtype: '' },
                  'Skyrim.esm|0x100E3': { category: 'Apparel', subtype: 'ring' } };
  let hold = false;
  const answer = ask => window.dovahhubItemIconReply(ask.token, ask.keys.map(key => known[key] ? Object.assign({ key, found: true }, known[key]) : { key, found: false }));
  window.dovahhubItemIcon = raw => { const ask = JSON.parse(raw); asks.push(ask); if (!hold) setTimeout(() => answer(ask), 10); };
  const page = '<div id="list"><span id="a"></span><span id="b"></span><span id="c"></span><span id="d"></span><span id="e"></span></div>';
  window.dovahhubModuleFiles = raw => { const id = JSON.parse(raw).module; setTimeout(() => window.dovahhubModuleFilesLoaded(id, { html: page, css: [], js: [] }), 10); };
  window.dovahhubModuleCall = raw => { const call = JSON.parse(raw); setTimeout(() => window.dovahhubModuleReply(call.token, {}), 10); };
  window.dovahhubSetModules(['works'], [{ id: 'works', tab: 'works', pageDir: 'modules/works/', version: '1', registered: true, pageOnly: true, settings: null }]);
  document.querySelector('.hearth-route-tab[data-route="module-works"]').click();
  const panel = document.querySelector('[data-route-panel="module-works"]');
  await until(() => panel.querySelector('#e'), 'the module page');
  const mod = window.dovahhubModule('works');
  verify(typeof mod.itemIcon === 'function', 'the module object has itemIcon');
  const el = id => panel.querySelector('#' + id);
  const iconOf = id => { const svg = el(id).querySelector('svg'); return svg ? (svg.querySelector('use').getAttribute('href') || '') : ''; };

  // Three icons asked together: one native call; the placeholder at once.
  const results = [mod.itemIcon(el('a'), 'Skyrim.esm|0x12EB7', 'mine'), mod.itemIcon(el('b'), 'Skyrim.esm|0x3EADE'), mod.itemIcon(el('c'), 'Nope.esp|0x999')];
  verify(el('a').querySelector('svg.wf-item-icon.wf-item-icon--none'), 'a placeholder shows at once');
  const found = await Promise.all(results);
  verify(asks.length === 1 && asks[0].keys.length === 3, 'icons asked for together are one native call');
  verify(found.join() === 'true,true,false', 'the Promise says whether an icon was found');
  verify(iconOf('a') === '#lt-onehand' && el('a').querySelector('svg').classList.contains('mine'), 'a sword gets DovahHub\'s sword icon, with the page\'s class');
  verify(iconOf('b') === '#cat-ingredients', 'an item with no kind gets its category\'s icon');
  verify(iconOf('c') === '#cat-misc' && el('c').querySelector('svg').classList.contains('wf-item-icon--none'), 'no such item: the placeholder stays');

  // Each key once for the page's life.
  await mod.itemIcon(el('d'), 'Skyrim.esm|0x12EB7');
  verify(asks.length === 1 && iconOf('d') === '#lt-onehand', 'a key already asked isn\'t asked again');
  // A bad key is never sent to native.
  verify(await mod.itemIcon(el('d'), '..\\evil|zz') === false && asks.length === 1 && iconOf('d') === '#cat-misc', 'a bad key gets the placeholder without asking');

  // A late answer for the element's old item is ignored.
  hold = true;
  const old = mod.itemIcon(el('e'), 'Skyrim.esm|0x100E3');
  await wait(20);
  verify(asks.length === 2, 'the new key is asked');
  await mod.itemIcon(el('e'), 'Skyrim.esm|0x3EADE');
  answer(asks[1]);
  verify(await old === false && iconOf('e') === '#cat-ingredients', 'the element shows its newest item, not the late answer');
  hold = false;

  // Outside the game (no native call): the placeholder, and no error.
  const saved = window.dovahhubItemIcon;
  window.dovahhubItemIcon = undefined;
  verify(await mod.itemIcon(el('a'), 'Other.esp|0x1') === false && iconOf('a') === '#cat-misc', 'outside the game the placeholder stays');
  window.dovahhubItemIcon = saved;
  return checks;
};
