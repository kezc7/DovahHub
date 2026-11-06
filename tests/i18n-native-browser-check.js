// node tests/module-host-browser-check.js --check tests/i18n-native-browser-check.js
// DHUB-56: text the plugin sends in English reaches every language: exact phrases, sentences with names
// and numbers (templates), dates, milestone tiers and travel place lists. English keeps the plugin's own
// wording, a language change updates text already on the page, and names and game records inside a
// sentence are left as they are. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const api = window.DovahHubI18n, N = api.native;
  const shown = value => { const el = document.createElement('span'); document.body.appendChild(el); api.setText(el, value); return el; };
  await api.setLanguage('en', false);
  const date = shown(N('Morndas, 17th of Last Seed'));
  const made = shown(N('Made Iron Dagger (3).'));
  const story = shown(N('Lydia began travelling with The Dragonborn.'));
  const travel = shown(N('I travelled on, discovering Riverwood, Helgen and 2 more places.'));
  const quest = shown(N('I completed “Blood and Honor”.'));
  const tier = shown(N('I earned Wanderer II, with 150 places discovered.'));
  check(date.textContent === 'Morndas, 17th of Last Seed' && made.textContent === 'Made Iron Dagger (3).', 'English shows the plugin’s own wording');
  await api.setLanguage('de', false);
  check(date.textContent === 'Morndas, 17. Letzte Saat', 'a date changes language in place: ' + date.textContent);
  check(made.textContent === 'Iron Dagger hergestellt (3).', 'a result with an item name and a count: ' + made.textContent);
  check(story.textContent === 'Lydia begann, mit Das Drachenblut zu reisen.', 'a story line, with a known phrase inside it translated: ' + story.textContent);
  check(travel.textContent === 'Ich reiste weiter und entdeckte Riverwood, Helgen und 2 weitere Orte.', 'a travel line’s place list: ' + travel.textContent);
  check(quest.textContent === 'Ich schloss “Blood and Honor” ab.', 'a quest name with “and” in it stays whole: ' + quest.textContent);
  check(tier.textContent === 'Ich errang Wanderer II, mit 150 entdeckte Orte.', 'a milestone with its tier: ' + tier.textContent);
  check(N('Sweetroll') === 'Sweetroll', 'a game record that is no phrase is returned as it is');
  check(String(api.ui('Equipped Steel Sword.')) === 'Steel Sword ausgerüstet.', 'results shown through ui() match templates too');
  await api.setLanguage('ja', false);
  check(date.textContent === '収穫の月17日（モルンダス）', 'Japanese date: ' + date.textContent);
  await api.setLanguage('en', false);
  check(made.textContent === 'Made Iron Dagger (3).' && travel.textContent.startsWith('I travelled on'), 'back to English, word for word');
  [date, made, story, travel, quest, tier].forEach(el => el.remove());
  return checks;
};
