// node tests/module-host-browser-check.js --check tests/damage-settings-browser-check.js
// DHUB-213 (merge cut 1): the Damage tab's Settings page by pad, DovahDamage's own check (its
// tests/settings-page-browser-check.js at 161c5a4, DDA-26) run under DovahHub's harness: headless Edge, simulated
// native, never Skyrim proof. Its page is web/modules/damage/, served by the harness at modules/damage/; the options
// are the DLL's own answer, which dhub-damage-tests writes to build/damage-options/ after every build. The team rule of
// 17 Nov asks that every control works on a pad and every setting survives a reload, so it:
//   1. walks the whole Settings page with the D-pad, past every control, and checks there is no native <select>
//      and that moving past a control never changes it;
//   2. changes every setting by pad (A on a toggle; A, a step, A on a slider; A, Down, A in a choice's list), and
//      checks each makes exactly one change, for its own key;
//   3. reloads the page and reads each setting back from the controls, against what was saved, then leaves the tab on
//      its Settings page, changes a setting meanwhile and comes back to check the page shows it (DDA-33);
//   4. without DovahHub's list (an older page), checks the choices are still buttons a pad can step;
//   5. the page's own rows (DDA-43, DDA-47): a style preset sends one "preset", Preview numbers one "preview", and Reset
//      to defaults asks first, sending nothing on Cancel and one "reset" on yes; and the Foes and Arsenal pages draw
//      their rows.
// The pad is fed the way the game feeds it (__dovahhubPad), as DovahHub's own checks do.
async page => {
  // run by vm.runInThisContext (tests/lib/cdp-page.cjs): Node's own modules through process, not require
  const fs = process.getBuiltinModule('node:fs');
  const path = process.getBuiltinModule('node:path');
  const optionsFile = path.join('build', 'damage-options', 'options-en.json');
  if (!fs.existsSync(optionsFile)) throw new Error(optionsFile + ' is missing: build dhub-damage-tests first (xmake build)');
  const options = JSON.parse(fs.readFileSync(optionsFile, 'utf8'));
  const english = JSON.parse(fs.readFileSync(path.join('src', 'features', 'damage', 'locales', 'en.json'), 'utf8'));
  const pageText = Object.fromEntries(Object.entries(english).filter(([key]) => key.startsWith('page.')));
  // the stored INI: every option's value as the DLL first gives it
  const defaults = {};
  options.sections.forEach((section) => section.rows.forEach((row) => { defaults[row.key] = row.value; }));

  // Runs in the page: the Damage feature's side of the relay, with the INI kept in __damageTest.ini.
  function stub(ini) {
    return `
    window.__damageTest = { calls: [], extra: [], ini: ${JSON.stringify(ini)}, options: ${JSON.stringify(options)}, text: ${JSON.stringify(pageText)} };
    window.dovahhubModuleFiles = function (raw) {
      const module = JSON.parse(raw).module;
      Promise.all(['index.html', 'damage.css', 'damage.js'].map(function (f) { return fetch('/modules/damage/' + f).then(function (r) { return r.text(); }); }))
        .then(function (t) { window.dovahhubModuleFilesLoaded(module, { html: t[0], css: [{ name: 'damage.css', text: t[1] }], js: [{ name: 'damage.js', text: t[2] }] }); });
    };
    window.dovahhubModuleCall = function (raw) {
      const call = JSON.parse(raw);
      const test = window.__damageTest;
      setTimeout(function () {
        let reply = { error: 'unknown request' };
        if (call.request === 'snapshot') {
          reply = { language: 'en', text: test.text, session: {}, lifetime: {}, current: null, last: null, fights: [], days: [], records: {}, followers: [],
            races: [{ name: 'Draugr', kills: 4, dealt: 900, taken: 120, hits: 30, biggestHit: 96, date: '17 Last Seed, 4E 201' }],
            arsenal: [{ formId: 26, name: 'Iron Sword', dealt: 600, hits: 20, kills: 3, biggestHit: 61 }, { formId: 27, name: 'Firebolt', dealt: 300, hits: 8, kills: 1, biggestHit: 52 }] };
        } else if (call.request === 'preset' || call.request === 'preview' || call.request === 'reset') {
          test.extra.push({ request: call.request, payload: call.payload || {} });
          reply = { ok: true, changed: 0, saved: true };
        } else if (call.request === 'options') {
          const answer = JSON.parse(JSON.stringify(test.options));
          answer.sections.forEach(function (s) { s.rows.forEach(function (row) { row.value = test.ini[row.key]; }); });
          reply = answer;
        } else if (call.request === 'setting') {
          const p = call.payload || {};
          test.calls.push({ key: p.key, value: p.value });
          if (!Object.prototype.hasOwnProperty.call(test.ini, p.key)) reply = { error: 'unknown setting' };
          else { test.ini[p.key] = p.value; reply = { ok: true, saved: true, value: p.value }; }
        } else if (call.request === 'selftest') {
          reply = {};
        }
        window.dovahhubModuleReply(call.token, reply);
      }, 5);
    };`;
  }


  // Runs in the page before each phase: DovahHub set up with a pad, and the Damage tab on its Settings page.
  const OPEN = `
    const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
    const until = async (fn, ms = 4000) => { const end = Date.now() + ms; while (Date.now() < end) { if (fn()) return true; await wait(25); } return false; };
    await DovahHubI18n.setLanguage('en', false);
    window.dovahhubSetSettings({ language: 'en', controllerAvailable: true, controllerEnabled: true, openModifier: 'leftShoulder', openButton: 'south', theme: 'skyrim' });
    window.__dovahhubPad(0, 0, 0, 0, 0, 0, 0);
    window.dovahhubSetModules(['damage'], [{ id: 'damage', tab: 'Damage', pageDir: 'modules/damage/', version: '0.5.0', registered: true, pageOnly: false,
      settings: { title: 'Damage', settings: [] } }]);
    await wait(150);
    document.querySelector('.hearth-route-tab[data-route="module-damage"]').click();
    const panel = document.querySelector('[data-route-panel="module-damage"]');
    if (!await until(() => panel.querySelectorAll('.ddmg .dv-tabs .dv-tab').length === 8)) throw Error('the Damage tab never drew its eight pages');
    const chips = panel.querySelectorAll('.ddmg .dv-tabs .dv-tab');
    const chip = name => panel.querySelector('.ddmg .dv-tabs .dv-tab[data-page="' + name + '"]');
    const page = () => Array.from(panel.querySelectorAll('.ddmg__page')).find(p => !p.hidden);
    async function openSettings() {
      chip('overview').click();
      await wait(50);
      chip('settings').click();
      const rows = __damageTest.options.sections.reduce((n, s) => n + s.rows.length, 0);
      if (!await until(() => page() && page().querySelectorAll('.dv-setting-row:not(.ddmg__extra)').length === rows)) throw Error('the Settings page never showed its ' + rows + ' settings');
      return page();
    }
    const controlsOf = settings => Array.from(settings.querySelectorAll('.dv-toggle, .dv-slider, .ddmg__choice'));
    const keyOf = control => {
      const rows = Array.from(control.closest('.ddmg__page').querySelectorAll('.dv-setting-row:not(.ddmg__extra)'));
      const index = rows.indexOf(control.closest('.dv-setting-row'));
      return __damageTest.options.sections.flatMap(s => s.rows)[index].key;
    };
    const shownValue = control => control.classList.contains('dv-toggle') ? control.getAttribute('aria-checked') === 'true'
      : control.classList.contains('dv-slider') ? Number(control.value) : control.dataset.value;
  `;

  const PAD = `
    const frames = n => new Promise(resolve => { let count = 0; (function tick() { if (++count > n) resolve(); else requestAnimationFrame(tick); })(); });
    const BUTTON = { up: 0x0001, down: 0x0002, left: 0x0004, right: 0x0008, a: 0x1000, b: 0x2000 };
    const feed = mask => window.__dovahhubPad(mask, 0, 0, 0, 0, 0, 0);
    async function press(name) { feed(BUTTON[name]); await frames(2); feed(0); await frames(4); }
    const menu = () => document.querySelector('.wf-select-menu');
    const focused = () => (menu() && menu().querySelector('[data-meridian-focused]')) || document.querySelector('[data-meridian-focused]');
  `;

  // 1 and 2: walk the page and change every setting by pad
  const WALK = OPEN + PAD + `
    const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
    check(window.DovahHubChoices && window.DovahHubChoices.version >= 2, 'DovahHub\\'s one list for every choice (DovahHubChoices, DHUB-134) is there');
    const settings = await openSettings();
    const controls = controlsOf(settings);
    const rows = __damageTest.options.sections.reduce((n, s) => n + s.rows.length, 0);
    check(controls.length === rows, 'every one of the ' + rows + ' settings has a control (' + controls.length + ')');
    check(panel.querySelectorAll('select').length === 0, 'no native <select> anywhere on the tab');
    check(settings.querySelectorAll('.ddmg__choice.wf-choice-button').length > 0, 'the choices are DovahHub\\'s choice buttons');

    const visited = new Set();
    const changed = new Set();
    let passive = 0;
    for (let step = 0; step < controls.length * 4 + 40 && changed.size < controls.length; step++) {
      await press('down');
      const at = focused();
      if (!at || !controls.includes(at) || visited.has(at)) continue;
      visited.add(at);
      // moving onto it changed nothing
      passive += __damageTest.calls.length;
      __damageTest.calls.length = 0;
      const key = keyOf(at);
      const before = shownValue(at);
      if (at.classList.contains('dv-toggle')) {
        await press('a');
      } else if (at.classList.contains('dv-slider')) {
        await press('a');
        await press(Number(at.value) < Number(at.max) ? 'right' : 'left');
        await press('a');
      } else {
        await press('a');
        if (!menu()) throw Error(key + ': A didn\\'t open its list');
        const choices = Array.from(menu().querySelectorAll('.wf-select-option'));
        const current = choices.findIndex(o => o.dataset.value === String(before));
        await press(current < choices.length - 1 ? 'down' : 'up');
        await press('a');
        if (menu()) throw Error(key + ': the list stayed open after A chose');
      }
      await wait(60);
      const calls = __damageTest.calls.splice(0);
      if (calls.length !== 1 || calls[0].key !== key) throw Error(key + ': expected one change for it, got ' + JSON.stringify(calls));
      if (String(shownValue(at)) === String(before)) throw Error(key + ': the control still shows ' + before);
      if (String(__damageTest.ini[key]) !== String(shownValue(at))) throw Error(key + ': saved ' + __damageTest.ini[key] + ', shows ' + shownValue(at));
      changed.add(key);
    }
    check(visited.size === controls.length, 'the D-pad reached every control (' + visited.size + ' of ' + controls.length + ')');
    check(passive === 0, 'moving the highlight past the controls changed nothing');
    check(changed.size === controls.length, 'every setting changed by pad, one change each (' + changed.size + ')');
    return { checks, ini: __damageTest.ini };
  `;

  // 3: after a reload, every control shows what was saved
  const READBACK = OPEN + `
    const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
    const settings = await openSettings();
    const wrong = controlsOf(settings).filter(c => String(shownValue(c)) !== String(__damageTest.ini[keyOf(c)])).map(c => keyOf(c));
    check(wrong.length === 0, 'after a reload every setting reads back as saved' + (wrong.length ? ' (not: ' + wrong.join(', ') + ')' : ''));
    check(__damageTest.calls.length === 0, 'reading them back changed nothing');
    // DDA-33: leave the tab on its Settings page, change a setting meanwhile (as DovahHub's own Settings tab would),
    // come back: the page shows the new value
    const toggle = controlsOf(settings).find(c => c.classList.contains('dv-toggle'));
    const toggleKey = keyOf(toggle);
    const other = document.querySelector('.hearth-route-tab[data-route="settings"]');
    if (!other) throw Error('DovahHub has no Settings tab to leave for');
    other.click();
    await wait(150);
    __damageTest.ini[toggleKey] = !__damageTest.ini[toggleKey];
    document.querySelector('.hearth-route-tab[data-route="module-damage"]').click();
    const showsNew = () => { const c = page() && controlsOf(page()).find(c => keyOf(c) === toggleKey); return Boolean(c) && shownValue(c) === __damageTest.ini[toggleKey]; };
    check(await until(showsNew), 'coming back to the tab on its Settings page shows a setting changed meanwhile (' + toggleKey + ')');
    check(__damageTest.calls.length === 0, 'and coming back changed nothing');
    return checks;
  `;

  // 4: an older page, with no DovahHubChoices: the choices are still buttons, and A steps one
  // 5: the page's own rows, and the Foes and Arsenal pages
  const EXTRAS = OPEN + `
    const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
    const settings = await openSettings();
    const style = settings.querySelector('.ddmg__style');
    check(!!style && style.textContent.includes('Default'), 'the Style row shows the preset the settings match (Default)');
    style.click();
    const menu = () => document.querySelector('.wf-select-menu');
    if (!await until(() => menu())) throw Error('the Style list never opened');
    const minimal = Array.from(menu().querySelectorAll('.wf-select-option')).find(o => o.dataset.value === 'Minimal');
    if (!minimal) throw Error('the Style list has no Minimal');
    minimal.click();
    await until(() => __damageTest.extra.length > 0);
    check(__damageTest.extra.length === 1 && __damageTest.extra[0].request === 'preset' && __damageTest.extra[0].payload.name === 'Minimal',
      'choosing a style sends one preset request, for it');
    check(__damageTest.calls.length === 0, 'and no single setting change');
    __damageTest.extra.length = 0;
    page().querySelector('.ddmg__preview').click();
    await wait(60);
    check(__damageTest.extra.length === 1 && __damageTest.extra[0].request === 'preview', 'Preview numbers sends one preview request');
    __damageTest.extra.length = 0;
    page().querySelector('.ddmg__reset').click();
    if (!await until(() => document.querySelector('.wf-module-confirm'))) throw Error('Reset to defaults did not ask first');
    const answer = yes => Array.from(document.querySelectorAll('.wf-module-confirm button'))[yes ? 0 : 1].click();
    answer(false);
    await wait(80);
    check(__damageTest.extra.length === 0, 'Reset to defaults asks first, and Cancel sends nothing');
    page().querySelector('.ddmg__reset').click();
    if (!await until(() => document.querySelector('.wf-module-confirm'))) throw Error('Reset to defaults did not ask the second time');
    answer(true);
    await until(() => __damageTest.extra.length > 0);
    check(__damageTest.extra.length === 1 && __damageTest.extra[0].request === 'reset', 'and its yes sends one reset request');
    chip('foes').click();
    await wait(60);
    check(page().textContent.includes('Draugr') && page().querySelectorAll('.dv-setting-row').length === 1, 'the Foes page draws its race');
    chip('arsenal').click();
    await wait(60);
    check(page().querySelectorAll('.dv-setting-row .ddmg__rowbar').length === 2, 'the Arsenal page draws each weapon and spell with its bar');
    return checks;
  `;

  const OLDER = `window.DovahHubChoices = undefined;` + OPEN + PAD + `
    const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
    const settings = await openSettings();
    const choices = Array.from(settings.querySelectorAll('.ddmg__choice'));
    check(choices.length > 0 && choices.every(c => c.tagName === 'BUTTON'), 'without DovahHub\\'s list the choices are still buttons');
    check(panel.querySelectorAll('select').length === 0, 'and there is still no native <select>');
    const first = choices[0];
    const key = keyOf(first);
    const before = first.dataset.value;
    let reached = false;
    for (let step = 0; step < 200 && !reached; step++) { await press('down'); reached = focused() === first; }
    check(reached, 'the D-pad reaches the first choice');
    await press('a');
    await wait(60);
    const calls = __damageTest.calls.splice(0);
    check(calls.length === 1 && calls[0].key === key && first.dataset.value !== before, 'A steps it to the next choice, one change');
    return checks;
  `;

  const run = async (script) => page.evaluate('(async () => {' + script + '})()');
  const checks = [];
  await run(stub(defaults));
  const walked = await run(WALK);
  checks.push(...walked.checks);
  for (const phase of [READBACK, OLDER, EXTRAS]) {
    await page.reload();
    await run(stub(walked.ini));
    checks.push(...await run(phase));
  }
  return checks;
}
