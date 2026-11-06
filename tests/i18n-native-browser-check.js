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
  // Keyed text: native says which template and parts made the words, so nothing is guessed, even for a
  // name that would fool matching by words ("Equipped Blade of Woe in your left hand" as one item name).
  api.learn([{ s: 'Equipped Blade in your left hand.', t: 'Equipped {0}.', a: ['Blade in your left hand'] },
    { s: 'Riverwood and Helgen', t: '{0} and {1}', a: ['Riverwood', 'Helgen'] },
    { s: 'I travelled on, discovering Riverwood and Helgen.', t: 'I travelled on, discovering {0}.', a: ['Riverwood and Helgen'] }]);
  check(String(N('Equipped Blade in your left hand.')) === 'Blade in your left hand ausgerüstet.', 'keyed text uses its own template and parts');
  check(String(N('I travelled on, discovering Riverwood and Helgen.')) === 'Ich reiste weiter und entdeckte Riverwood und Helgen.', 'a keyed part that is itself keyed text is translated too');
  // Native English nobody can translate is logged once, so gaps show in DovahHub.log.
  const logged = [];
  const realLog = window.dovahhubLog;
  window.dovahhubLog = line => logged.push(line);
  N('Something native says that the catalogue has never heard of.');
  N('Something native says that the catalogue has never heard of.');
  api.learn([{ s: 'Brand new words', t: 'Brand new {0}', a: ['words'] }]);
  N('Brand new words');
  window.dovahhubLog = realLog;
  check(logged.filter(l => l.includes('never heard of')).length === 1, 'an untranslated native text is logged once: ' + logged.length);
  check(logged.some(l => l.includes('no catalogue entry for native template "Brand new {0}"')), 'a keyed template missing from the catalogue is logged');
  // DHUB-57: the game's 12-hour clock reads as a 24-hour one outside English, again after a change.
  const night = shown(N('10:42 PM')), midnight = shown(N('12:05 AM')), noon = shown(N('12:30 PM'));
  const stamped = shown(N('Morndas, 17th of Last Seed, 9:15 AM'));
  check(night.textContent === '22:42' && midnight.textContent === '00:05' && noon.textContent === '12:30', 'German times: ' + [night, midnight, noon].map(e => e.textContent).join(' '));
  check(stamped.textContent === 'Morndas, 17. Letzte Saat, 09:15', 'a date with its time: ' + stamped.textContent);
  await api.setLanguage('ja', false);
  check(date.textContent === '収穫の月17日（モルンダス）', 'Japanese date: ' + date.textContent);
  await api.setLanguage('en', false);
  check(made.textContent === 'Made Iron Dagger (3).' && travel.textContent.startsWith('I travelled on'), 'back to English, word for word');
  check(night.textContent === '10:42 PM' && stamped.textContent === 'Morndas, 17th of Last Seed, 9:15 AM', 'English keeps the game’s clock');
  [date, made, story, travel, quest, tier, night, midnight, noon, stamped].forEach(el => el.remove());
  return checks;
};
