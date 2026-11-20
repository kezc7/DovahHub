// node tests/module-host-browser-check.js --check tests/page-reload-browser-check.js
// DHUB-139: the Hub page comes back whole when the UI host loads it again mid-play. Magelight releases hidden views when
// the game runs short of video memory and loads each page again when it's shown, or once memory has been back a while;
// the new page has lost everything sent to it. A stand-in native sends what DovahHub sends at every page load
// (OnDOMReady in src/hub/Gifts.inc): dovahhubClosed when closed, the modules, the settings with the live view state; and,
// for a page loaded again while open, the open again (ReplayOpen in src/hub/Library.inc). Three loads again:
// - while open, on an add-on tab: theme, every Settings control, the registered add-on tabs with their own state, the
//   same tab, the add-on told its tab is shown, and the pad moving the highlight;
// - while closed: nothing reopens, the pad does nothing, and the next open works;
// - the same on PrismaUI, which sends the same calls at its DOM ready.
// tests/page-reload-source.cjs holds the native side: one DOM-ready setup per load, and these calls.
async page => {
  const checks = [];
  const check = (ok, name) => { if (!ok) throw new Error(name); checks.push(name); };
  const ADDONS = [['chronicle', 'Chronicle'], ['damage', 'DovahDamage'], ['works', 'DovahWorks']];
  // DovahHub.ini as the player left it: not the page's defaults.
  const SETTINGS = {
    controllerAvailable: true, controllerEnabled: true, openModifier: 'rightShoulder', openButton: 'south', openKey: 49, shortcutStatus: 'ok',
    theme: 'skyrim-green', language: 'en', relationshipsLayout: 'cards', craftingTakeover: false, takeoverStations: '', alchemyProbe: false,
    containerTest: false, barterTest: false, improveTest: false, alchemyScreen: false, enchantTest: false, giftTest: false,
    museumMarkers: true, museumTab: true, museumAvailable: true, museumListsFound: true, ostimEncounters: false, hideEncounterCounts: true,
    autoPortraits: false, peopleInventories: true, web: { enabled: false, port: 8711, network: false, code: '' }, nativeItem3D: true,
    selfTest: false, ostimFound: true, version: '0.99.14-beta'
  };
  // What native keeps across the page's loads: the view state the page last sent, and each add-on's own state.
  let viewState = null;

  // The stand-in native's listeners and the add-on pages, on each new page.
  const listen = () => page.evaluate(addons => {
    window.__viewState = null;
    window.__addon = [];
    window.__saves = 0;
    window.dovahhubSaveViewState = raw => { window.__viewState = JSON.parse(raw); };
    window.dovahhubAskKeyOwner = () => Promise.resolve({});
    ['dovahhubSaveSettings', 'dovahhubSetTheme', 'dovahhubSetLanguage'].forEach(name => { window[name] = () => { window.__saves += 1; }; });
    const script = id => '(function () {' +
      'var mod = window.dovahhubModule(' + JSON.stringify(id) + ');' +
      'window.__addon.push(' + JSON.stringify(id + ' loaded') + ');' +
      'mod.onEvent(function (name) { window.__addon.push(' + JSON.stringify(id + ' ') + ' + name); });' +
      'mod.call("state", {}).then(function (reply) { mod.root.querySelector("[data-addon]").textContent = reply.text; });' +
      '})();';
    window.dovahhubModuleFiles = raw => {
      const id = JSON.parse(raw).module;
      setTimeout(() => window.dovahhubModuleFilesLoaded(id, { html: '<p data-addon="' + id + '">waiting</p><button type="button" class="wf-button">' + id + ' action</button>', css: [], js: [{ name: id + '.js', text: script(id) }] }), 10);
    };
    window.dovahhubModuleCall = raw => {
      const call = JSON.parse(raw);
      setTimeout(() => window.dovahhubModuleReply(call.token, call.request === 'state' ? { text: call.module + ': the state its DLL keeps' } : {}), 5);
    };
    void addons;
  }, ADDONS);
  // OnDOMReady's calls, in its order, then ReplayOpen's when open.
  const load = (open, host) => page.evaluate(({ settings, addons, viewState, open, host }) => {
    const ids = addons.map(a => a[0]);
    const registered = addons.map(([id, tab]) => ({ id, tab, pageDir: 'modules/' + id + '/', version: '1', registered: true, pageOnly: false, settings: null }));
    if (!open) window.dovahhubClosed();
    window.dovahhubSetModules(ids, registered);
    window.dovahhubSetSettings(Object.assign({}, settings, { modules: ids, registeredModules: registered, viewState, host }));
    if (open) {
      window.dovahhubOpening('');
      if (window.dovahhubStoryResume) window.dovahhubStoryResume();
    }
  }, { settings: SETTINGS, addons: ADDONS, viewState, open, host });
  const addonsIn = () => page.evaluate(ids => ids.every(id => {
    const tab = document.querySelector('.hearth-route-tab[data-route="module-' + id + '"]');
    const text = document.querySelector('[data-route-panel="module-' + id + '"] [data-addon]');
    return tab && !tab.hidden && text && text.textContent === id + ': the state its DLL keeps';
  }), ADDONS.map(a => a[0]));
  const until = async (what, test) => {
    for (let i = 0; i < 60; ++i) { if (await test()) return; await page.waitForTimeout(50); }
    throw new Error('timed out: ' + what);
  };
  const route = () => page.evaluate(() => { const tab = document.querySelector('.hearth-route-tab.is-active'); return tab ? tab.dataset.route : ''; });
  const show = async name => {
    await page.evaluate(name => {
      const tab = document.querySelector('.hearth-route-tab[data-route="' + name + '"]');
      const group = document.querySelector('.wf-nav-group[data-group="' + tab.dataset.group + '"]');
      if (group) group.click();
      if (tab.getAttribute('aria-selected') !== 'true') tab.click();
    }, name);
    await page.waitForTimeout(600);  // past the page's 400 ms view-state timer
  };
  // Every control on Settings, as the player sees it.
  const settingsShown = async () => {
    await show('settings');
    return page.evaluate(() => Object.fromEntries(Array.from(document.querySelectorAll('[data-route-panel="settings"] [aria-checked], [data-route-panel="settings"] button[data-choice], [data-route-panel="settings"] input[type=number]'))
      .filter(el => el.id).map(el => [el.id, el.matches('[data-choice], input') ? el.value : el.getAttribute('aria-checked')])));
  };
  // The game's pad, fed as native feeds it: one press of the D-pad down. Where the highlight is, after it starts on the
  // active tab.
  const padDown = () => page.evaluate(async () => {
    const frames = n => new Promise(resolve => { let count = 0; (function tick() { if (++count > n) resolve(); else requestAnimationFrame(tick); })(); });
    const start = document.querySelector('.hearth-route-tab.is-active');
    start.focus({ preventScroll: true });
    start.dispatchEvent(new FocusEvent('focusin', { bubbles: true }));
    await frames(2);
    window.__dovahhubPad(0, 0, 0, 0, 0, 0, 0); await frames(3);
    window.__dovahhubPad(0x0002, 0, 0, 0, 0, 0, 0); await frames(3);
    window.__dovahhubPad(0, 0, 0, 0, 0, 0, 0); await frames(3);
    const at = document.querySelector('[data-meridian-focused]');
    return { moved: !!at && at !== start, at: at ? (at.id || at.dataset.route || at.tagName) : '' };
  });
  const keep = async () => { viewState = await page.evaluate(() => window.__viewState) || viewState; };

  // The first load, then play: open, look at Settings, and end on an add-on's tab.
  await listen();
  await load(false, 'Magelight 1.9.3');
  await load(true, 'Magelight 1.9.3');
  await until('the add-on tabs and their state at the first load', addonsIn);
  const first = await settingsShown();
  check(Object.keys(first).length >= 12, 'Settings shows its controls (' + Object.keys(first).length + ')');
  const theme = await page.evaluate(() => document.documentElement.dataset.theme);
  check(theme === 'skyrim-green', 'the first load shows the saved theme');
  await show('module-works');
  await keep();
  check(viewState && viewState.route === 'module-works', 'native holds the tab the player is on (' + JSON.stringify(viewState) + ')');
  await page.waitForTimeout(400);
  check((await padDown()).moved, 'the pad moves the highlight before the reload');

  // 1. Loaded again while open (a released page shown again): the open comes again.
  await page.reload();
  await listen();
  check(await page.evaluate(() => !document.querySelector('.hearth-route-tab[data-route="module-works"]')), 'a page loaded again starts without the add-on tabs (what the player saw)');
  await load(true, 'Magelight 1.9.3');
  await until('the add-on tabs and their state after a load again while open', addonsIn);
  await page.waitForTimeout(300);
  check(await route() === 'module-works', 'back on the tab the player was on (' + await route() + ')');
  check(await page.evaluate(() => window.__addon.includes('works tabShown')), 'the add-on on screen is told its tab is shown (' + await page.evaluate(() => window.__addon.join(', ')) + ')');
  check(await page.evaluate(() => document.documentElement.dataset.theme) === 'skyrim-green', 'the saved theme, not the default');
  await page.waitForTimeout(400);
  const pad = await padDown();
  check(pad.moved, 'the pad moves the highlight after the load again (to ' + pad.at + ')');
  const again = await settingsShown();
  for (const id of Object.keys(first)) check(again[id] === first[id], 'Settings ' + id + ' shows what is saved (' + first[id] + ', got ' + again[id] + ')');
  check(await page.evaluate(() => window.__saves) === 0, 'a load again saves no setting');
  await show('module-works');
  await keep();

  // 2. Loaded again while closed (memory back a while): it stays closed.
  await page.evaluate(() => window.dovahhubClosed());
  await page.reload();
  await listen();
  await load(false, 'Magelight 1.9.3');
  await until('the add-on tabs and their state after a load again while closed', addonsIn);
  check(await page.evaluate(() => !window.__addon.some(e => /tabShown/.test(e))), 'closed: no add-on is told its tab is shown');
  await page.waitForTimeout(400);
  check(!(await padDown()).moved, 'closed: the pad does nothing (its poll is paused)');
  check(await route() === 'module-works', 'closed: the page keeps the tab for the next open');
  // The next open, as OpenView sends it.
  await page.evaluate(() => { window.dovahhubOpening(''); if (window.dovahhubStoryResume) window.dovahhubStoryResume(); });
  await page.waitForTimeout(400);
  check((await padDown()).moved, 'the next open: the pad moves the highlight');
  check(await page.evaluate(() => window.__addon.includes('works tabShown')), 'the next open: the add-on is told its tab is shown');

  // 3. PrismaUI: the same calls at its DOM ready give the same page.
  await page.evaluate(() => window.dovahhubClosed());
  await page.reload();
  await listen();
  await load(false, 'PrismaUI');
  await load(true, 'PrismaUI');
  await until('the add-on tabs and their state on PrismaUI', addonsIn);
  await page.waitForTimeout(400);
  check(await route() === 'module-works', 'PrismaUI: back on the same tab');
  check((await padDown()).moved, 'PrismaUI: the pad moves the highlight');
  const prisma = await settingsShown();
  check(Object.keys(first).every(id => prisma[id] === first[id]), 'PrismaUI: every Settings control shows what is saved');
  check(await page.evaluate(() => document.documentElement.dataset.theme) === 'skyrim-green', 'PrismaUI: the saved theme');
  return checks;
}
