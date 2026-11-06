// node tests/module-host-browser-check.js --check tests/menu-links-browser-check.js
// DHUB-63: the page tells native which of DovahHub's own tabs to list under DovahHub's DovahMenu row,
// named as the tab bar names them, in the page's language; a tab switched off drops out, and module tabs
// are never sent (they keep their own children). Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const sent = [];
  window.dovahhubMenuText = raw => sent.push(JSON.parse(raw));
  const last = () => sent[sent.length - 1];
  const route = (p, r) => (p.tabs.find(t => t.route === r) || {}).name;
  await DovahHubI18n.setLanguage('en', false);
  await wait(600);
  // The first send can come before the listener exists; a language change always sends.
  await DovahHubI18n.setLanguage('fr', false);
  await wait(600);
  let p = last();
  check(!!p && p.language === 'fr', 'sent on a language change (' + sent.length + ' sends)');
  check(route(p, 'inventory') === 'Inventaire' && route(p, 'journey') && route(p, 'character'), 'French tab names: ' + p.tabs.map(t => t.route + '=' + t.name).join(', '));
  check(p.tabDescription === 'DovahHub, onglet {0}' && /^[^A-Za-z]*\S/.test(p.description) && p.description !== "The people you've met, your companions, your character and your story", 'the row and child descriptions in French: ' + p.description);
  check(p.tabs.every(t => t.route.indexOf('module-') !== 0) && new Set(p.tabs.map(t => t.route)).size === p.tabs.length, 'no module tabs, no repeats');
  const count = sent.length;
  window.dispatchEvent(new CustomEvent('dovahhubLanguageChanged', { detail: { language: 'fr' } }));
  await wait(600);
  check(sent.length === count, 'nothing is sent again when nothing changed');
  const magic = document.querySelector('.hearth-route-tab[data-route="magic"]');
  magic.classList.add('wf-module-off');
  await wait(600);
  check(!route(last(), 'magic') && route(last(), 'inventory'), 'a tab switched off in Settings drops out');
  magic.classList.remove('wf-module-off');
  await wait(600);
  check(route(last(), 'magic') === 'Magie', 'and comes back when switched on');
  await DovahHubI18n.setLanguage('en', false);
  await wait(600);
  p = last();
  check(route(p, 'inventory') === 'Inventory' && p.tabDescription === 'DovahHub, on the {0} tab', 'back to English');
  return checks;
};
