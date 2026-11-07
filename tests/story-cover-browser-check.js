// node tests/module-host-browser-check.js --check tests/story-cover-browser-check.js
// SAVE-LEAK: Your Story's cover shows this playthrough's card picture (native names it per playthrough), and no
// face at all before one is made, never the last character's. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const fixture = { available: true, epoch: 1, revision: 0, options: { enabled: true, detailed: false, notifications: false, chapters: true, dates: true, categories: 15, perspective: 'first' },
    character: { name: 'Ada', race: 'Breton', level: 25 }, rows: [], chapterList: [{ id: 1, title: 'A record begins', date: 'Morndas', count: 2 }], latest: [], related: [], counts: {}, totalEvents: 2, page: 0, pages: 1, total: 2, chapter: 0 };
  let card = '';
  window.dovahhubGetStory = raw => { const r = JSON.parse(raw); setTimeout(() => window.dovahhubSetStory(Object.assign({}, fixture, { generation: r.generation, cardPicture: card })), 5); };
  window.dovahhubStoryAction = () => {};
  window.dovahhubSetModules(['story']);
  await DovahHubI18n.setLanguage('en', false);
  document.querySelector('.hearth-route-tab[data-route="story"]').click();
  await wait(120);
  const face = () => document.querySelector('.wf-story-cover-face');
  check(!face() || !face().getAttribute('src'), 'no picture yet: no face (' + (face() && face().getAttribute('src')) + ')');
  card = 'portraits/card-0123456789abcdef.png';
  document.getElementById('story-refresh').click();
  await wait(120);
  check(face() && face().getAttribute('src').startsWith('portraits/card-0123456789abcdef.png'), 'this playthrough\'s picture: ' + (face() && face().getAttribute('src')));
  card = 'portraits/card-player.png';
  document.getElementById('story-refresh').click();
  await wait(120);
  check(!face() || !face().getAttribute('src'), 'an old shared picture name is never shown');
  return checks;
};
