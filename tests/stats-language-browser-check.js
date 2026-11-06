// node tests/module-host-browser-check.js --check tests/stats-language-browser-check.js
// DHUB-61: Stats shows the game's counters and its categories in the page's language. A vanilla counter
// is named from the catalogue by its engine name; a counter a mod adds keeps the game's own label. The
// rail reads as the game's menu does (Combat, Quêtes). Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const api = window.DovahHubI18n;
  const names = { General: ['Locations Discovered', 'Days Passed', 'Gold Found', 'Mod Counter Of Things'], Quest: ['Quests Completed', "Thieves' Guild Quests Completed"],
    Combat: ['People Killed', 'Critical Strikes'], Magic: ['Dragon Souls Collected', 'Shouts Learned'], Crafting: ['Potions Mixed'], Crime: ['Largest Bounty', 'The Pale Bounty', 'Whiterun Bounty'] };
  const entries = [];
  Object.entries(names).forEach(([category, list]) => list.forEach((name, i) => entries.push({ name, label: name, category, value: 10 + i })));
  window.dovahhubSetStats({ available: true, entries });
  const rail = document.getElementById('stats-rail');
  const pick = category => rail.querySelector('[data-category="' + category + '"]').click();
  const rows = () => Array.from(document.querySelectorAll('#stats-list .wf-stats-row dt')).map(dt => dt.textContent);
  const railText = category => rail.querySelector('[data-category="' + category + '"] b').textContent;
  await api.setLanguage('en', false);
  pick('General');
  check(rows().join('|') === 'Locations Discovered|Days Passed|Gold Found|Mod Counter Of Things', 'English names: ' + rows().join('|'));
  await api.setLanguage('fr', false);
  check(rows().join('|') === 'Lieux découverts|Jours écoulés|Or trouvé|Mod Counter Of Things', 'French names, a mod counter as the game labels it: ' + rows().join('|'));
  check(railText('Combat') === 'Combat' && railText('Quest') === 'Quêtes' && railText('Crime') === 'Crimes', 'French rail: ' + ['General', 'Quest', 'Combat', 'Magic', 'Crafting', 'Crime'].map(railText).join(', '));
  pick('Quest');
  check(document.getElementById('stats-title').textContent === 'Quêtes', 'the list title follows the rail: ' + document.getElementById('stats-title').textContent);
  check(rows()[1] === 'Quêtes de la Guilde des voleurs terminées', 'a faction counter: ' + rows()[1]);
  pick('Crime');
  check(rows().join('|') === 'Prime la plus élevée|Prime : Pale|Prime : Blancherive', 'bounties by hold: ' + rows().join('|'));
  // Every vanilla counter has a name in every language.
  const vanilla = ['Locations Discovered', 'Dungeons Cleared', 'Hours Waiting', 'Standing Stones Found', 'Werewolf Transformations', 'Misc Objectives Completed', 'Questlines Completed',
    'Automatons Killed', 'Bunnies Slaughtered', 'Words Of Power Unlocked', 'Times Shouted', 'Magic Items Made', 'Nirnroots Found', 'Wings Plucked', 'Total Lifetime Bounty', 'Items Pickpocketed', 'Trespasses', 'Tribal Orcs Bounty'];
  for (const code of ['de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko']) {
    await api.setLanguage(code, false);
    const untranslated = vanilla.filter(name => { const m = api.ui(name); return typeof m !== 'object' || String(m) === name; });
    check(untranslated.length === 0, code + ': every vanilla counter named (' + untranslated.join(', ') + ')');
    check(!['Quest', 'Combat', 'Crime'].map(railText).some(t => /^(Suche|Ricerca|Búsqueda|Combattre|Dövüş)$/.test(t)), code + ': rail in the game\'s words: ' + ['Quest', 'Combat', 'Crime'].map(railText).join(', '));
  }
  await api.setLanguage('en', false);
  check(railText('Quest') === 'Quests' && rows()[0] === 'Largest Bounty', 'back to English');
  pick('General');
  return checks;
};
