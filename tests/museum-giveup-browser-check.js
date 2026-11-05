// node tests/module-host-browser-check.js --check tests/museum-giveup-browser-check.js [shot.png]
// DHUB-44: the museum is asked for, nothing ever comes back, and after the retries the page
// shows the give-up message itself (in English), not the "on their way" wait. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const asked = [];
  window.dovahhubGetMuseum = raw => asked.push(raw);  // never answers
  window.dovahhubSetSettings({ modules: [], museumTab: true, museumAvailable: true });
  await DovahHubI18n.setLanguage('en', false);
  // The retry waits 1.5 s each time; run them at once so the check is quick, then restore.
  const realTimeout = window.setTimeout;
  window.setTimeout = (fn, ms, ...rest) => realTimeout(fn, ms === 1500 ? 1 : ms, ...rest);
  const list = document.getElementById('museum-list');
  const shown = () => {
    const title = list.querySelector('.hearth-empty-title'), note = list.querySelector('.hearth-empty-note');
    return { title: title ? title.textContent : '', note: note ? note.textContent : '' };
  };
  try {
    const tab = document.getElementById('museum-tab');
    check(!tab.hidden, 'museum tab shows when Legacy is in the game');
    tab.click();
    check(shown().title === 'Reading the museum…', 'first the page says it is reading the museum');
    for (let i = 0; i < 100 && shown().title === 'Reading the museum…'; ++i) await new Promise(resolve => realTimeout(resolve, 20));
  } finally {
    window.setTimeout = realTimeout;
  }
  check(asked.length === 4, 'asked once and again three times (' + asked.length + ')');
  const text = shown();
  check(text.title === 'The museum didn’t arrive', 'gives up with the shown title: ' + text.title);
  check(text.note === 'Legacy’s lists were read but didn’t reach this page. Close DovahHub and open the Museum again; DovahHub.log says what was sent.',
    'and the shown advice: ' + text.note);
  const before = asked.length;
  await new Promise(resolve => realTimeout(resolve, 1700));
  check(asked.length === before, 'nothing more is asked after giving up');
  return checks;
};
