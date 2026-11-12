// node tests/module-host-browser-check.js --check tests/story-cover-browser-check.js
// SAVE-LEAK: Your Story's cover shows this playthrough's card picture (native names it per playthrough), and no
// face at all before one is made, never the last character's. Simulated native only.
// DHUB-86: the test server has no portraits/, so a picture the cover asks for fails to load and the page removes the
// face, as it should for a missing file; whether it survived depended on how fast the 404 came. The cover's face is
// recorded as it's drawn instead, and the removal is checked as its own case.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const fixture = { available: true, epoch: 1, revision: 0, options: { enabled: true, detailed: false, notifications: false, chapters: true, dates: true, categories: 15, perspective: 'first' },
    character: { name: 'Ada', race: 'Breton', level: 25 }, rows: [], chapterList: [{ id: 1, title: 'A record begins', date: 'Morndas', count: 2 }], latest: [], related: [], counts: {}, totalEvents: 2, page: 0, pages: 1, total: 2, chapter: 0 };
  let card = '';
  window.dovahhubGetStory = raw => { const r = JSON.parse(raw); setTimeout(() => window.dovahhubSetStory(Object.assign({}, fixture, { generation: r.generation, cardPicture: card })), 5); };
  window.dovahhubStoryAction = () => {};
  // Each cover drawn: the face it was drawn with ('' for none), before any load error can remove it.
  const drawn = [];
  new MutationObserver(records => records.forEach(record => record.addedNodes.forEach(node => {
    if (node.nodeType !== 1) return;
    const cover = node.matches('.wf-story-cover') ? node : node.querySelector('.wf-story-cover');
    if (!cover) return;
    const face = cover.querySelector('.wf-story-cover-face');
    drawn.push(face ? face.getAttribute('src') || '' : '');
  }))).observe(document.body, { childList: true, subtree: true });
  const draw = async () => { const before = drawn.length; for (let i = 0; i < 100 && drawn.length === before; ++i) await wait(20); if (drawn.length === before) throw Error('Timed out: the cover'); return drawn.at(-1); };
  window.dovahhubSetModules(['story']);
  await DovahHubI18n.setLanguage('en', false);
  document.querySelector('.hearth-route-tab[data-route="story"]').click();
  let src = await draw();
  check(src === '', 'no picture yet: no face (' + src + ')');
  card = 'portraits/card-0123456789abcdef.png';
  document.getElementById('story-refresh').click();
  src = await draw();
  check(src.startsWith('portraits/card-0123456789abcdef.png'), 'this playthrough\'s picture: ' + src);
  await wait(300);
  check(!document.querySelector('.wf-story-cover-face'), 'a picture that fails to load leaves no broken image');
  card = 'portraits/card-player.png';
  document.getElementById('story-refresh').click();
  src = await draw();
  check(src === '', 'an old shared picture name is never shown (' + src + ')');
  return checks;
};
