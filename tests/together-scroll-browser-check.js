// DHUB_TEST_WIDTH=1920 DHUB_TEST_HEIGHT=1080 node tests/module-host-browser-check.js --check tests/together-scroll-browser-check.js
// DHUB-62: on Companions > Together only the moments list scrolls. Nothing round it scrolls or is cut
// off, a short history needs no scrollbar, and the model stays shown. Run at 1920x1080 and 1280x720.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const frame = () => new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const rects = [];
  window.dovahhubLoadPersonPortrait = () => {};
  window.dovahhubSetPeopleRect = raw => rects.push(JSON.parse(raw));
  window.dovahhubSetPeopleCamera = () => {};
  window.dovahhubGetPeopleStatus = raw => { const g = JSON.parse(raw).generation; setTimeout(() => window.dovahhubPeopleStatus({ generation: g, status: 'Ready' }), 0); };
  window.dovahhubGetTogether = () => {};
  await DovahHubI18n.setLanguage('en', false);
  document.querySelector('.hearth-route-tab[data-route="companions"]').click();
  window.dovahhubSetCompanions({ companions: [{ id: 'Sally.esp|000801', name: 'Sally', race: 'Nord', following: true, refId: 0x801, loaded: true, level: 30 }] });
  await wait(600);
  document.querySelector('[data-companion-view="together"]').click();
  const copy = document.getElementById('companion-together').closest('.hearth-companion-copy');
  const list = document.getElementById('together-moments');
  const scrollers = () => [copy, ...copy.querySelectorAll('*')].filter(el => {
    const y = getComputedStyle(el).overflowY;
    return (y === 'auto' || y === 'scroll') && el.scrollHeight > el.clientHeight + 1;
  });
  const show = count => {
    const moments = [];
    for (let i = 0; i < count; ++i) moments.push({ days: 100 + i, date: 'Day ' + i, kind: i % 3 ? 'discovery' : 'quest', text: 'Moment ' + i, place: 'Riften', first: i === 0 });
    window.dovahhubSetTogether({ key: 'Sally.esp|000801', available: true, companion: { name: 'Sally', since: { date: 'Day 1', place: 'Riften' }, daysTogether: 12, foes: 30, dragons: 1, places: 9, quests: 4, gifts: 2, withYou: true, moments } });
  };
  const size = innerWidth + 'x' + innerHeight;
  show(80);
  await frame(); await frame();
  const scrolling = scrollers();
  check(scrolling.length === 1 && scrolling[0] === list, size + ': only the moments scroll (' + scrolling.map(el => el.id || el.className).join(', ') + ')');
  const box = copy.getBoundingClientRect();
  const cut = [...copy.querySelectorAll('h2, .wf-together-stats, #together-filters, #together-moments')].filter(el => {
    const r = el.getBoundingClientRect();
    return r.height > 0 && (r.top < box.top - 1 || r.bottom > box.bottom + 1);
  });
  check(cut.length === 0, size + ': the name, totals, filters and list fit the column (' + cut.map(el => el.id || el.className).join(', ') + ')');
  check(list.clientHeight >= 96, size + ': the list keeps a usable height (' + list.clientHeight + 'px)');
  list.scrollTop = list.scrollHeight;
  check(list.scrollTop > 0 && copy.scrollTop === 0, size + ': scrolling the list moves the list, not the column');
  show(2);
  await frame(); await frame();
  check(scrollers().length === 0, size + ': a short history needs no scrollbar');
  check((rects[rects.length - 1] || {}).visible === true, size + ': the model is still shown');
  return checks;
};
