// node tests/module-host-browser-check.js --check tests/settings-reload-browser-check.js
// DHUB-135 (TEAM-RULES, 17 Nov): every setting is written on change, read back at load and applied without a reload.
// A stand-in native keeps DovahHub.ini as the game does: each page call that saves a setting updates it and answers with
// the settings again (dovahhubSetSettings), as RefreshSettings does. Every visible control on Settings is changed once
// through the page (a click, a choice in a dropdown's list, a number typed), each must send exactly one save carrying
// it, and the page shows the answer; then the page is reloaded, given the saved settings as at load, and every control
// must read back as it was left. Simulated native: DovahHub.ini's own write and read are DovahHub's (SaveSettings /
// LoadSettings), checked by tests/settings-ini-source.cjs.
async page => {
  const checks = [];
  const check = (ok, name) => { if (!ok) throw new Error(name); checks.push(name); };
  const initial = {
    controllerAvailable: true, controllerEnabled: true, openModifier: 'leftShoulder', openButton: 'south', openKey: 37, shortcutStatus: 'ok',
    theme: 'skyrim', language: 'en', relationshipsLayout: 'cards', craftingTakeover: false, takeoverStations: '', alchemyProbe: false,
    containerTest: false, barterTest: false, improveTest: false, alchemyScreen: false, enchantTest: false, giftTest: false,
    museumMarkers: false, museumTab: true, museumAvailable: true, museumListsFound: true, ostimEncounters: true, hideEncounterCounts: false,
    autoPortraits: true, peopleInventories: false, companionHudAvailable: true, companionHud: false, web: { enabled: false, port: 8710, network: false, code: '' }, nativeItem3D: true,
    modules: [], selfTest: false, ostimFound: true,
    // DHUB-213: Settings > Features ([Features] in DovahHub.ini)
    features: { damage: true, damageNumbers: true, menu: true, heraldry: true }
  };
  // The stand-in native: which call saves which setting, as the plugin's handlers do (src/hub/Settings.inc).
  const install = ini => page.evaluate(ini => {
    window.__ini = ini;
    window.__saves = [];
    const on = (field) => (p, i) => { i[field] = p.on === true; };
    const savers = {
      dovahhubSetFeature: (p, i) => { i.features = Object.assign({}, i.features, { [p.name]: p.on === true }); },
      dovahhubSaveSettings: (p, i) => { i.controllerEnabled = p.controllerEnabled; i.openModifier = p.openModifier; i.openButton = p.openButton; i.openKey = p.openKey; },
      dovahhubSetTheme: (p, i) => { i.theme = p.theme; },
      dovahhubSetLanguage: (p, i) => { i.language = p.language; },
      dovahhubSetRelationshipsLayout: (p, i) => { i.relationshipsLayout = p.layout; },
      dovahhubSetCraftingTakeover: (p, i) => { i.craftingTakeover = p.on === true; if ('stations' in p) i.takeoverStations = p.stations; },
      dovahhubSetAlchemyProbe: on('alchemyProbe'), dovahhubSetMuseumMarkers: on('museumMarkers'), dovahhubSetMuseumTab: on('museumTab'),
      dovahhubSetNativeItem3D: on('nativeItem3D'), dovahhubSetAutoPortraits: on('autoPortraits'), dovahhubSetPeopleInventories: on('peopleInventories'),
      dovahhubSetCompanionHud: on('companionHud'), dovahhubSetHideEncounterCounts: on('hideEncounterCounts'), dovahhubSetOStimEncounters: on('ostimEncounters'),
      dovahhubSetImproveTest: on('improveTest'), dovahhubSetAlchemyScreen: on('alchemyScreen'), dovahhubSetEnchantTest: on('enchantTest'),
      dovahhubSetContainerTest: on('containerTest'), dovahhubSetBarterTest: on('barterTest'), dovahhubSetGiftTest: on('giftTest'),
      dovahhubSetWebAccess: (p, i) => {
        i.web = Object.assign({}, i.web);
        if (typeof p.enabled === 'boolean') i.web.enabled = p.enabled;
        if (typeof p.network === 'boolean') i.web.network = p.network;
        if (Number.isInteger(p.port) && p.port >= 1024 && p.port <= 65535) i.web.port = p.port;
        if (i.web.network && !i.web.code) i.web.code = '123456';
      }
    };
    Object.entries(savers).forEach(([name, apply]) => {
      window[name] = raw => {
        const payload = JSON.parse(raw);
        __saves.push({ name, payload });
        apply(payload, __ini);
        setTimeout(() => window.dovahhubSetSettings(Object.assign({}, __ini, { outcome: 'saved' })), 5);
      };
    });
    window.dovahhubAskKeyOwner = () => Promise.resolve({});
    window.dovahhubSaveViewState = () => {};
    window.dovahhubSetSettings(JSON.parse(JSON.stringify(ini)));
  }, ini);
  const openSettings = async () => {
    await page.locator('.wf-nav-group[data-group="settings"]').click();
    await page.evaluate(() => { const tab = document.querySelector('.hearth-route-tab[data-route="settings"]'); if (tab.getAttribute('aria-selected') !== 'true') tab.click(); });
    await page.waitForTimeout(200);
  };
  // Every control on Settings a player can change: switches, dropdowns and typed numbers.
  const controlIds = () => page.evaluate(() => Array.from(document.querySelectorAll('[data-route-panel="settings"] [aria-checked], [data-route-panel="settings"] button[data-choice], [data-route-panel="settings"] input[type=number]'))
    .filter(el => el.id && el.getClientRects().length && getComputedStyle(el).visibility !== 'hidden').map(el => el.id));
  const stateOf = ids => page.evaluate(ids => Object.fromEntries(ids.map(id => {
    const el = document.getElementById(id);
    return [id, !el ? null : el.matches('[data-choice], input') ? el.value : el.getAttribute('aria-checked')];
  })), ids);
  const saves = () => page.evaluate(() => __saves.length);

  await install(initial);
  await openSettings();
  const ids = await controlIds();
  check(ids.length >= 12, 'Settings has its controls (' + ids.length + ')');
  check(await page.evaluate(() => document.querySelectorAll('[data-route-panel="settings"] select').length) === 0, 'no native <select> on Settings');
  check(ids.includes('setting-companion-hud'), 'the Companion HUD checkbox is shown on Magelight');
  const before = await stateOf(ids);
  check(before['setting-companion-hud'] === 'false', 'the Companion HUD defaults to off');
  for (const id of ids) {
    const el = page.locator('#' + id);
    if (await el.isDisabled()) continue;
    const from = (await stateOf([id]))[id];
    const count = await saves();
    if (await el.evaluate(e => e.matches('[data-choice]'))) {
      // A dropdown: its list opened, then each other choice in turn until the page takes one (an open button that's
      // the same as the modifier is refused, and sends nothing).
      const choices = await el.evaluate(e => e.options.filter(o => !o.disabled && o.value !== e.value).map(o => o.value));
      for (const value of choices) {
        await el.selectOption(value);
        await page.waitForTimeout(60);
        if (await saves() > count) break;
      }
    } else if (await el.evaluate(e => e.matches('input[type=number]'))) {
      await el.fill(String(Number(from) + 1));
      await el.press('Enter');
      await el.evaluate(e => e.blur());
    } else {
      await el.click();
    }
    await page.waitForTimeout(80);
    const sent = (await page.evaluate(n => __saves.slice(n), count));
    check(sent.length === 1, id + ': one save on change (' + sent.map(s => s.name + ' ' + JSON.stringify(s.payload)).join(', ') + ')');
    const to = (await stateOf([id]))[id];
    check(to !== from, id + ': the page shows the new value (' + from + ' to ' + to + ')');
  }
  const after = await stateOf(ids);
  const changed = ids.filter(id => after[id] !== before[id]);
  check(changed.length >= ids.length - 2, 'every control was changed (' + changed.length + ' of ' + ids.length + ')');
  const saved = await page.evaluate(() => JSON.parse(JSON.stringify(__ini)));

  // A reload: a fresh page, given DovahHub.ini's settings as the plugin sends them when it opens.
  await page.reload();
  await install(saved);
  await openSettings();
  const back = await stateOf(ids);
  for (const id of ids) check(back[id] === after[id], id + ': read back after a reload (' + after[id] + ', got ' + back[id] + ')');
  return checks;
}
