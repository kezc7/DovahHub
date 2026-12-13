// node tests/module-host-browser-check.js --check tests/story-cover-browser-check.js
// SAVE-LEAK: Your Story's cover shows this playthrough's card picture (native names it per playthrough), and no
// face at all before one is made, never the last character's. Simulated native only.
// DHUB-86: the test server has no portraits/, so a picture the cover asks for fails to load and the page removes the
// face, as it should for a missing file; whether it survived depended on how fast the 404 came. The cover's face is
// recorded as it's drawn instead, and the removal is checked as its own case.
// DHUB-239: the picture is in SKSE/Plugins/DovahHub/pictures, so the cover asks native for it (dovahhubGetImage); the
// face it was drawn with is the path it asked for, and native's answer (a picture, or none) is checked on its own.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const fixture = { available: true, epoch: 1, revision: 0, options: { enabled: true, detailed: false, notifications: false, chapters: true, dates: true, categories: 15, perspective: 'first' },
    character: { name: 'Ada', race: 'Breton', level: 25 }, rows: [], chapterList: [{ id: 1, title: 'A record begins', date: 'Morndas', count: 2 }], latest: [], related: [], counts: {}, totalEvents: 2, page: 0, pages: 1, total: 2, chapter: 0 };
  let card = '';
  const PNG = 'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNkYAAAAAYAAjCB0C8AAAAASUVORK5CYII=';
  const asked = [];
  let answer = null;
  window.dovahhubGetImage = raw => { const path = JSON.parse(raw).path; asked.push(path); setTimeout(() => window.dovahhubImageData({ path, dataUrl: answer }), 5); };
  window.dovahhubGetStory = raw => { const r = JSON.parse(raw); setTimeout(() => window.dovahhubSetStory(Object.assign({}, fixture, { generation: r.generation, cardPicture: card })), 5); };
  window.dovahhubStoryAction = () => {};
  // Each cover drawn: the face it was drawn with ('' for none), before any load error can remove it.
  const drawn = [];
  new MutationObserver(records => records.forEach(record => record.addedNodes.forEach(node => {
    if (node.nodeType !== 1) return;
    const cover = node.matches('.wf-story-cover') ? node : node.querySelector('.wf-story-cover');
    if (!cover) return;
    const face = cover.querySelector('.wf-story-cover-face');
    drawn.push(face ? face.dataset.pictureFor || face.getAttribute('src') || '' : '');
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
  check(src === 'portraits/card-0123456789abcdef.png', 'this playthrough\'s picture: ' + src);
  await wait(300);
  check(asked.at(-1) === 'portraits/card-0123456789abcdef.png', 'native is asked for it: ' + asked.at(-1));
  check(!document.querySelector('.wf-story-cover-face'), 'a picture native can\'t send leaves no broken image');
  answer = PNG;
  document.getElementById('story-refresh').click();
  src = await draw();
  await wait(300);
  const face = document.querySelector('.wf-story-cover-face');
  check(face && /^(blob:|data:image\/png)/.test(face.getAttribute('src') || ''), 'the picture native sends is shown: ' + (face && face.getAttribute('src')));
  answer = null;
  card = 'portraits/card-player.png';
  document.getElementById('story-refresh').click();
  src = await draw();
  check(src === '', 'an old shared picture name is never shown (' + src + ')');
  return checks;
};
