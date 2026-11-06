// node tests/module-host-browser-check.js --check tests/journey-language-browser-check.js
// DHUB-60: a Journey entry arrives as what it is about (kind, name, level), and the page words it in its
// language, again on a language change. Day headers, the first-entry date and the bottom bar's date follow
// the language too; a search finds an entry by the words shown. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const api = window.DovahHubI18n;
  const day = 'Morndas, 17th of Last Seed';
  window.dovahhubSetJourney({ entries: [
    { seq: 0, kind: 'level', name: '12', value: '', detail: '', days: 1, date: day + ', 9:15 AM', location: 'Whiterun' },
    { seq: 1, kind: 'location', name: 'Riverwood', value: '', detail: '', days: 1, date: day + ', 10:42 PM', location: '' },
    { seq: 2, kind: 'quest', name: 'Bleak Falls Barrow', value: '', detail: 'Main Quest', days: 1, date: day + ', 11:00 PM', location: 'Riverwood' },
    { seq: 3, kind: 'dragon', name: 'Mirmulnir', value: '', detail: '', days: 1, date: day + ', 11:10 PM', location: '' },
    { seq: 4, kind: 'soul', name: '', value: '', detail: '', days: 1, date: day + ', 11:11 PM', location: '' },
    { seq: 5, kind: 'skill', name: 'One-Handed', value: '25', detail: '', days: 1, date: day + ', 11:30 PM', location: '' }
  ], dropped: 0 });
  window.dovahhubSetPlayer({ name: 'Dovahkiin', level: 12, carry: null, gold: 10, time: '11:30 PM', date: day });
  const list = document.getElementById('journey-list');
  const rows = () => Array.from(list.querySelectorAll('.hearth-journey-entry b')).map(b => b.textContent);
  const header = () => list.querySelector('.hearth-list-group').textContent;
  await api.setLanguage('en', false);
  check(rows().join('|') === 'One-Handed reached 25|Absorbed a dragon soul|Slew Mirmulnir|Completed Bleak Falls Barrow|Discovered Riverwood|Reached level 12', 'English sentences, newest first: ' + rows().join('|'));
  check(header() === day && document.getElementById('journey-fact-since').textContent === day + ', 9:15 AM', 'English dates as the game writes them');
  check(document.getElementById('journey-fact-soul').textContent === '1' && document.getElementById('journey-fact-quest').textContent === '1', 'a dragon soul counts though it names nothing');
  await api.setLanguage('fr', false);
  const fr = rows();
  check(fr[0] === 'À une main : niveau 25 atteint' && fr[3] === 'Quête terminée : Bleak Falls Barrow' && fr[4] === 'Riverwood découvert' && fr[5] === 'Niveau 12 atteint', 'French sentences, built from the names: ' + fr.join('|'));
  check(!/Completed|Discovered|reached|Slew|Absorbed/.test(fr.join(' ')), 'no English left in the French rows');
  check(header() !== day && !/Last Seed/.test(header()), 'the day header is in French: ' + header());
  check(!/Last Seed/.test(document.getElementById('journey-fact-since').textContent), 'the first entry date is in French: ' + document.getElementById('journey-fact-since').textContent);
  check(!/Last Seed/.test(document.getElementById('player-date').textContent), 'the bottom bar date is in French: ' + document.getElementById('player-date').textContent);
  check(/Quête principale|principale/i.test(list.textContent), 'the quest category is in French');
  const search = document.getElementById('journey-search');
  search.value = 'découvert'; search.dispatchEvent(new Event('input'));
  check(rows().length === 1 && rows()[0] === 'Riverwood découvert', 'a search finds the words shown in French');
  search.value = ''; search.dispatchEvent(new Event('input'));
  await api.setLanguage('en', false);
  check(rows()[3] === 'Completed Bleak Falls Barrow' && header() === day, 'back to English in place');
  return checks;
};
