// node tests/module-host-browser-check.js --check tests/self-test-browser-check.js [shot.png]
// DHUB-74: Settings > Diagnostics > Run self-test on the page, with simulated native: hidden unless switched on, the
// question first, the live list in order, the summary, DovahHub's own page checks (theme, language, the tab sweep) and its
// preview box. Never Skyrim proof.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (predicate, what, ms = 4000) => { for (const end = Date.now() + ms; Date.now() < end;) { if (predicate()) return; await wait(30); } throw new Error('Timed out: ' + what); };
  const runs = [], answers = [], loads = [], person = [];
  window.dovahhubSelfTestRun = raw => runs.push(raw);
  window.dovahhubSelfTestPage = raw => answers.push(JSON.parse(raw));
  window.dovahhubLoadModulePreview = raw => loads.push(JSON.parse(raw));
  window.dovahhubLoadPersonPortrait = raw => person.push(JSON.parse(raw));
  window.dovahhubSetPeopleRect = () => {};
  window.dovahhubSetPeopleCamera = () => {};
  window.dovahhubGetPeopleStatus = raw => setTimeout(() => window.dovahhubPeopleStatus({ generation: JSON.parse(raw).generation, status: 'Ready' }), 10);

  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  const box = document.getElementById('selftest'), button = document.getElementById('selftest-run');
  const status = document.getElementById('selftest-status'), rows = document.getElementById('selftest-rows'), stage = document.getElementById('selftest-stage');
  verify(box && box.hidden, 'hidden before native says anything');
  window.dovahhubSelfTestState({ enabled: false, running: false, rows: [] });
  verify(box.hidden, 'hidden while DovahHub.ini [Debug] bSelfTest=0');
  window.dovahhubSelfTestState({ enabled: true, running: false, finished: false, runId: '', rows: [] });
  verify(!box.hidden && !button.disabled && stage.hidden, 'shown with bSelfTest=1; the preview box only during a run');

  // The question first; No runs nothing.
  button.click();
  await until(() => document.querySelector('.wf-module-confirm'), 'the question');
  const question = document.querySelector('.wf-module-confirm');
  verify(question.textContent.includes('This changes the current save. Use a save you can throw away.'), 'asks first, with the card\'s wording');
  question.querySelectorAll('button')[1].click();
  await wait(100);
  verify(runs.length === 0, 'No runs nothing');
  button.click();
  await until(() => document.querySelector('.wf-module-confirm'), 'the question again');
  document.querySelector('.wf-module-confirm button').click();
  await until(() => runs.length === 1, 'the run');
  verify(!stage.hidden, 'Yes starts it, with the preview box on screen');

  // The live list: in order, once each.
  window.dovahhubSelfTestState({ enabled: true, running: true, runId: 'r1', current: 'dovahhub', rows: [], totals: {} });
  verify(button.disabled && status.textContent.includes('dovahhub'), 'while it runs the button waits and the status names the mod');
  window.dovahhubSelfTestRow({ n: 0, module: 'dovahhub', step: 'pump', result: 'pass', detail: 'frame thread' });
  window.dovahhubSelfTestRow({ n: 1, module: 'dovahhub', step: 'preview', result: 'skip', detail: 'no save is loaded' });
  window.dovahhubSelfTestRow({ n: 1, module: 'dovahhub', step: 'preview', result: 'skip', detail: 'no save is loaded' });
  window.dovahhubSelfTestRow({ n: 3, module: 'dovahhub', step: 'later', result: 'pass', detail: '' });
  verify(rows.children.length === 2, 'rows in order and once each');
  verify(rows.children[0].textContent.includes('PASS') && rows.children[1].classList.contains('is-skip'), 'results shown as PASS/FAIL/SKIP');
  // A state that already has these rows doesn't draw them again; one with the next adds it.
  window.dovahhubSelfTestState({ enabled: true, running: true, runId: 'r1', current: 'stable', rows: [
    { n: 0, module: 'dovahhub', step: 'pump', result: 'pass', detail: 'frame thread' },
    { n: 1, module: 'dovahhub', step: 'preview', result: 'skip', detail: 'no save is loaded' },
    { n: 2, module: 'dovahhub', done: true, pass: 1, fail: 0, skip: 1, ms: 40 }], totals: {} });
  verify(rows.children.length === 3 && rows.children[2].classList.contains('is-done') && rows.children[2].textContent.includes('1 passed, 0 failed, 1 skipped'), 'the module\'s totals row');

  // The end: totals, the file, the mods without a self-test.
  window.dovahhubSelfTestState({ enabled: true, running: false, finished: true, runId: 'r1', file: 'DovahSuite-SelfTest-r1.log', rows: [
    { n: 0, module: 'dovahhub', step: 'pump', result: 'pass', detail: 'frame thread' },
    { n: 1, module: 'dovahhub', step: 'preview', result: 'skip', detail: 'no save is loaded' },
    { n: 2, module: 'dovahhub', done: true, pass: 1, fail: 0, skip: 1, ms: 40 },
    { n: 3, module: 'stable', step: 'timeout', result: 'fail', detail: 'timed out' },
    { n: 4, module: 'stable', done: true, pass: 0, fail: 1, skip: 0, ms: 180000 }], totals: { pass: 1, fail: 1, skip: 1 }, without: ['wheel'] });
  verify(rows.children.length === 5 && rows.children[3].classList.contains('is-fail'), 'a failed step stands out');
  verify(status.textContent.includes('1 passed, 1 failed, 1 skipped') && status.textContent.includes('DovahSuite-SelfTest-r1.log') && status.textContent.includes('wheel'),
    'the summary: totals, the file and the mods with no self-test');
  verify(!button.disabled && stage.hidden, 'ready for another run');
  window.dovahhubSelfTestState({ enabled: true, running: true, runId: 'r2', current: 'dovahhub', rows: [], totals: {} });
  verify(rows.children.length === 0, 'a new run starts a new list');
  window.dovahhubSelfTestRefused('running');
  verify(status.textContent.includes('already running'), 'a second run is refused with a reason');

  // DovahHub's own preview goes in its box on Settings.
  stage.hidden = false;
  // DHUB-112: below the fold, the box is brought into view first (a box off screen is never drawn, so never captured).
  const spacer = document.createElement('div');
  spacer.style.height = '4000px';
  box.parentElement.insertBefore(spacer, box);
  const scroller = (function find(node) { for (; node; node = node.parentElement) { if (node.scrollHeight > node.clientHeight + 4 && /auto|scroll/.test(getComputedStyle(node).overflowY)) return node; } return null; })(stage.parentElement);
  const scrolledBefore = scroller ? scroller.scrollTop : 0;
  if (scroller) scroller.scrollTop = 0;
  const below = stage.getBoundingClientRect();
  verify(below.top > window.innerHeight, 'the box starts below the fold');
  window.dovahhubModulePreviewShow('dovahhub', 5, 'selftest-stage', false);
  const brought = stage.getBoundingClientRect();
  verify(brought.top >= 0 && brought.bottom <= window.innerHeight + 1, 'showing DovahHub\'s own preview brings its box into view: ' + Math.round(brought.top) + '..' + Math.round(brought.bottom));
  await until(() => loads.length === 1, 'the preview load');
  verify(loads[0].handle === 5 && stage.classList.contains('is-live'), 'ShowPreview for DovahHub\'s own check draws in Settings > Diagnostics');
  await until(() => !stage.classList.contains('is-loading'), 'the preview drawn');
  window.dovahhubModulePreviewHide('dovahhub', 5);
  verify(!stage.classList.contains('is-live'), 'and HidePreview takes it away');
  // And a run's box comes into view as it appears.
  if (scroller) scroller.scrollTop = 0;
  stage.hidden = true;
  window.dovahhubSelfTestState({ enabled: true, running: true, runId: 'r3', current: 'dovahhub', rows: [], totals: {} });
  const appeared = stage.getBoundingClientRect();
  verify(!stage.hidden && appeared.top >= 0 && appeared.bottom <= window.innerHeight + 1, 'a run\'s box comes into view as it appears');
  window.dovahhubSelfTestState({ enabled: true, running: false, finished: true, runId: 'r3', rows: [], totals: {} });
  spacer.remove();
  if (scroller) scroller.scrollTop = scrolledBefore;
  window.scrollTo(0, 0);

  // The page's checks: the theme bridge and the language, as a module page sees them.
  const lang = DovahHubI18n.getLanguage();
  window.dovahhubSelfTestAsk({ token: 't1', kind: 'theme', lang });
  await until(() => answers.length === 1, 'the theme answer');
  const theme = answers[0];
  const step = name => theme.steps.find(s => s.step === name);
  verify(theme.token === 't1' && step('theme').result === 'pass' && /theme reaches/.test(step('theme').detail), 'the theme reaches a module panel: ' + step('theme').detail);
  verify(step('language').result === 'pass', 'the language matches');
  window.dovahhubSelfTestAsk({ token: 't2', kind: 'theme', lang: lang === 'fr' ? 'de' : 'fr' });
  await until(() => answers.length === 2, 'the second theme answer');
  verify(answers[1].steps.find(s => s.step === 'language').result === 'fail', 'a different language is a FAIL');
  verify(!document.querySelector('[data-route-panel="settings"] > .wf-module-panel'), 'the probe panel is removed');
  verify(/--dv-accent-rgb \d+, ?\d+, ?\d+\)/.test(step('theme').detail), 'the detail names the value it found');
  // A broken bridge is caught: a module panel whose accent no longer follows the theme.
  const breaker = document.createElement('style');
  breaker.textContent = '.wf-module-panel { --dv-accent-rgb: 1, 2, 3; }';
  document.head.appendChild(breaker);
  window.dovahhubSelfTestAsk({ token: 't2b', kind: 'theme', lang });
  await until(() => answers.some(a => a.token === 't2b'), 'the broken-bridge answer');
  breaker.remove();
  const broken = answers.find(a => a.token === 't2b').steps.find(s => s.step === 'theme');
  verify(broken.result === 'fail' && broken.detail.includes('--dv-accent-rgb'), 'a broken bridge is a FAIL: ' + broken.detail);

  // The tab sweep: each tab with a 3D preview, back on Settings at the end. Only the Character tab has someone here.
  window.dovahhubSetCharacter({ available: true, name: 'Lydia Stormblade', race: 'Nord', refId: 0x14 });
  window.dovahhubSelfTestAsk({ token: 't3', kind: 'tabs', lang });
  await until(() => answers.some(a => a.token === 't3'), 'the sweep', 30000);
  const sweep = answers.find(a => a.token === 't3').steps;
  verify(sweep.map(s => s.step).join() === 'tabs.people,tabs.companions,tabs.family,tabs.wardrobe,tabs.character', 'every tab with a preview, in order: ' + sweep.map(s => s.step + ' ' + s.result).join(', '));
  verify(sweep.find(s => s.step === 'tabs.character').result === 'pass', 'Character draws the player: ' + sweep.find(s => s.step === 'tabs.character').detail);
  verify(sweep.filter(s => s.result === 'skip').every(s => /nothing to show|is off/.test(s.detail)), 'an empty tab is a SKIP with the reason, not a FAIL');
  verify(!document.querySelector('[data-route-panel="settings"]').hidden, 'back on Settings at the end');

  // 0.99.0: the Map pans with its layers on (frame times), the Ledger opens and draws, back on Settings.
  const W = 'Skyrim.esm|0x3C';
  window.dovahhubAtlasGet = () => setTimeout(() => window.dovahhubSetAtlas({ epoch: 1, world: W, list: [{ id: 'trail', source: 'hub', default: true }, { id: 'kills', source: 'hub', default: true }],
    layers: { trail: true, kills: true }, story: [], homes: [], modules: [], sessions: [],
    trail: { sessions: [1, 2, 3].map(n => ({ id: n, start: n, end: n, open: n === 3, legs: [[[-40000 + n * 9000, -20000], [-30000 + n * 9000, 0], [-20000 + n * 9000, 10000]]] })), grid: [], cell: 4096 },
    kills: { cell: 2048, cells: [[3, 4, 2], [-2, 1, 5]] } }), 10);
  window.dovahhubAtlasChange = () => {};
  window.dovahhubLedgerGet = () => setTimeout(() => window.dovahhubSetLedger({ rows: [], range: 'session', category: 'all' }), 10);
  window.dovahhubLedgerChange = () => {};
  window.dovahhubSetMap({ markers: [{ name: 'Whiterun', x: 0, y: 0, world: W, type: 'city', known: true, canTravel: true },
    { name: 'Riften', x: 150000, y: -100000, world: W, type: 'city', known: true, canTravel: true }],
    worlds: [{ id: W, name: 'Skyrim', map: null }], player: { x: 0, y: 0, world: W, heading: 0 } });
  window.dovahhubSelfTestAsk({ token: 't4', kind: 'features', lang });
  await until(() => answers.some(a => a.token === 't4'), 'the 0.99.0 page checks', 30000);
  const features = answers.find(a => a.token === 't4').steps;
  verify(features.map(s => s.step).join() === 'atlas.pan,ledger.page', 'the Map pan, then the Ledger: ' + features.map(s => s.step + ' ' + s.result + ' (' + s.detail + ')').join(', '));
  const pan = features[0];
  verify(/median frame [\d.]+ ms, 90% within [\d.]+ ms/.test(pan.detail) && /the layers back when it settled/.test(pan.detail) && /pan over (\d+)/.exec(pan.detail)[1] > 0, 'the pan reports its frame times over the drawn layers: ' + pan.detail);
  verify(features[1].result === 'pass' && /drawn in \d+ ms/.test(features[1].detail), 'the Ledger opens and draws: ' + features[1].detail);
  verify(!document.querySelector('[data-route-panel="settings"]').hidden, 'back on Settings after the 0.99.0 checks');
  return checks;
};
