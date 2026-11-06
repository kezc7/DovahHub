// node tests/module-host-browser-check.js --check tests/story-export-browser-check.js
// DHUB-57: Your Story's Markdown export is written by the page in its language: native sends the whole
// story with how each line was built, the page writes it and sends it back with the export. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const actions = [];
  const fixture = { available: true, epoch: 1, revision: 0, options: { enabled: true, detailed: false, notifications: false, chapters: true, dates: true, categories: 15, perspective: 'first' },
    character: { name: 'Ada', race: 'Breton', level: 25 }, rows: [], chapterList: [{ id: 1, title: 'A record begins', date: 'Morndas', count: 2 }], latest: [], related: [], counts: {}, totalEvents: 2, page: 0, pages: 1, total: 2, chapter: 0 };
  const reply = generation => window.dovahhubSetStory(Object.assign({}, fixture, { generation: generation }));
  const book = { name: 'Ada_*', dates: true, dropped: false, chapters: [{ id: 1, title: 'A record begins', entries: [
    { date: 'Morndas, 17th of Last Seed', text: 'I travelled on, discovering Riverwood and Helgen.' },
    { date: 'Morndas, 17th of Last Seed', text: 'Made Iron Dagger (3).' }] }],
    learn: [{ s: 'Riverwood and Helgen', t: '{0} and {1}', a: ['Riverwood', 'Helgen'] },
      { s: 'I travelled on, discovering Riverwood and Helgen.', t: 'I travelled on, discovering {0}.', a: ['Riverwood and Helgen'] },
      { s: 'Made Iron Dagger (3).', t: 'Made {0} ({1}).', a: ['Iron Dagger', '3'] }] };
  window.dovahhubGetStory = raw => { const r = JSON.parse(raw); setTimeout(() => reply(r.generation), 5); };
  window.dovahhubStoryAction = raw => {
    const a = JSON.parse(raw); actions.push(a);
    setTimeout(() => { if (a.op === 'book') window.dovahhubStoryBook(book); reply(a.generation); }, 5);
  };
  window.dovahhubSetModules(['story']);
  await DovahHubI18n.setLanguage('fr', false);
  document.querySelector('.hearth-route-tab[data-route="story"]').click();
  await wait(100);
  document.getElementById('story-export-markdown').click();
  await wait(150);
  check(actions.length === 2 && actions[0].op === 'book' && actions[1].op === 'export' && actions[1].format === 'markdown', 'the book is asked for, then the export sent: ' + actions.map(a => a.op).join(', '));
  const text = actions[1].text || '';
  check(text.startsWith('# Votre histoire — Ada\\_\\*\n'), 'the title in French, the name escaped: ' + text.split('\n')[0]);
  check(/Ich|discovering|Made /.test(text) === false && text.includes('Riverwood') && text.includes('Iron Dagger'), 'every line in French, names kept:\n' + text);
  check(/^## Chapitre\s1\s\S\sUn r/m.test(text) && !/Last Seed/.test(text), 'chapter heading and dates in French:\n' + text);
  document.getElementById('story-export-json').click();
  await wait(60);
  check(actions[2].op === 'export' && actions[2].format === 'json' && actions[2].text === undefined, 'the JSON export is native\'s, unchanged');
  await DovahHubI18n.setLanguage('en', false);
  return checks;
};
