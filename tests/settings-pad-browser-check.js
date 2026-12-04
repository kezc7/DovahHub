// node tests/module-host-browser-check.js --check tests/settings-pad-browser-check.js
// DHUB-113: on Settings, the D-pad's Up and Down always move to the next or previous row, whatever
// control is highlighted, and Left and Right stay in their row (or change a slider or number after A). DHUB-134: A on
// a dropdown opens its list, the pad moves in it, A chooses (one change), B closes it unchanged. The pad
// is fed the way the game feeds it (__dovahhubPad), so the whole path runs: the poll, the page's own
// navigation and the controller's default handling. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const frames = n => new Promise(resolve => { let count = 0; (function tick() { if (++count > n) resolve(); else requestAnimationFrame(tick); })(); });
  const BUTTON = { up: 0x0001, down: 0x0002, left: 0x0004, right: 0x0008, a: 0x1000, b: 0x2000 };
  const feed = mask => window.__dovahhubPad(mask, 0, 0, 0, 0, 0, 0);
  // A press is one press, however slow the frames: with the game running beside the test a held button could pass the
  // controller's 380 ms repeat and move two rows. This check is about where a press lands, not about holding, so the
  // repeat's timer is pushed out of reach while it runs (restored at the end).
  const realSetTimeout = window.setTimeout;
  window.setTimeout = function (fn, ms) { return realSetTimeout.apply(window, [fn, ms === 380 ? 600000 : ms].concat(Array.prototype.slice.call(arguments, 2))); };
  async function press(name) {
    feed(BUTTON[name]);
    await frames(2);
    feed(0);
    await frames(4);
  }
  const menu = () => document.querySelector('.wf-select-menu');
  // While a list is open its own navigation scope marks the option, and the dropdown keeps its parent scope's mark.
  const focused = () => (menu() && menu().querySelector('[data-meridian-focused]')) || document.querySelector('[data-meridian-focused]');
  const name = el => !el ? 'nothing' : el.id || el.dataset.station || el.dataset.screen || el.getAttribute('aria-label') || el.textContent.trim().slice(0, 30) || el.className;

  await DovahHubI18n.setLanguage('en', false);
  // As the game sends it with a pad in use, so the controller rows are live.
  const hudRequests = [];
  window.dovahhubSetCompanionHud = raw => hudRequests.push(JSON.parse(raw).on);
  window.dovahhubSetSettings({ companionHudAvailable: true, companionHud: false, language: 'en', controllerAvailable: true, controllerEnabled: true, openModifier: 'leftShoulder', openButton: 'south', theme: 'skyrim' });
  feed(0);
  await frames(6);
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  await wait(200);
  const body = document.querySelector('[data-route-panel="settings"] .hearth-settings-body');

  function controls() {
    return Array.from(body.querySelectorAll('button,input,select,textarea,a[href],[tabindex],[data-meridian-focusable]')).filter(e => {
      if (e.tabIndex < 0 || e.matches(':disabled,[aria-disabled=true]') || e.closest('[hidden],[inert],[aria-hidden=true]')) return false;
      const style = getComputedStyle(e);
      return style.visibility !== 'hidden' && e.getClientRects().length > 0;
    });
  }
  // Rows: controls that overlap top to bottom share a row, in page order (the panel scrolls, so
  // the positions are read with its scroll added back).
  function rowsOf(list) {
    const scroller = body.closest('.hearth-panel');
    const at = e => { const r = e.getBoundingClientRect(); return { top: r.top + scroller.scrollTop, bottom: r.bottom + scroller.scrollTop }; };
    const rows = [];
    list.map(e => ({ e, r: at(e) })).sort((a, b) => a.r.top - b.r.top).forEach(({ e, r }) => {
      const row = rows.find(x => r.top < x.bottom - 2 && r.bottom > x.top + 2);
      if (row) { row.items.push(e); row.top = Math.min(row.top, r.top); row.bottom = Math.max(row.bottom, r.bottom); }
      else rows.push({ top: r.top, bottom: r.bottom, items: [e] });
    });
    return rows;
  }
  const rowOf = (rows, el) => rows.findIndex(row => row.items.includes(el));

  async function walk(label) {
    const all = controls();
    const rows = rowsOf(all);
    check(rows.length >= 8, label + ': Settings has its rows (' + rows.length + ')');
    const chord = rows[rowOf(rows, document.getElementById('setting-open-modifier'))];
    check(chord && chord.items.includes(document.getElementById('setting-open-button')) && rowOf(rows, document.getElementById('setting-controller-enabled')) >= 0,
      label + ': the controller rows are there, the open chord\'s two dropdowns on one row');
    // Down from the first control visits every row in order, one press each.
    rows[0].items[0].focus();
    await frames(2);
    check(focused() === rows[0].items[0], label + ': the highlight starts on ' + name(rows[0].items[0]));
    for (let i = 1; i < rows.length; i++) {
      const from = focused();
      await press('down');
      const now = focused();
      check(rowOf(rows, now) === i, label + ': Down from ' + name(from) + ' (row ' + (i - 1) + ') lands on row ' + i + ' (' + rows[i].items.map(name).join(', ') + '), not ' + name(now));
    }
    const last = focused();
    await press('down');
    check(focused() === last, label + ': Down on the last row stays put');
    // Up walks back to the top, one row a press, then on to the tab bar.
    for (let i = rows.length - 2; i >= 0; i--) {
      const from = focused();
      await press('up');
      const now = focused();
      check(rowOf(rows, now) === i, label + ': Up from ' + name(from) + ' (row ' + (i + 1) + ') lands on row ' + i + ', not ' + name(now));
    }
    await press('up');
    check(focused() && focused().classList.contains('hearth-route-tab'), label + ': Up from the first row goes to the tab bar');
    // Left and Right stay in their row, and reach every control in it.
    for (let i = 0; i < rows.length; i++) {
      const row = rows[i];
      row.items[0].focus();
      await frames(2);
      const seen = new Set([focused()]);
      for (const dir of ['right', 'right', 'right', 'right', 'right', 'right', 'right', 'right', 'left', 'left', 'left', 'left', 'left', 'left', 'left', 'left']) {
        await press(dir);
        check(rowOf(rows, focused()) === i, label + ': ' + dir + ' on row ' + i + ' stays in its row, not ' + name(focused()));
        seen.add(focused());
        if (seen.size === row.items.length && dir === 'right') break;
      }
      check(row.items.every(e => seen.has(e)), label + ': Left and Right reach every control on row ' + i + ' (' + row.items.map(name).join(', ') + ')');
    }
    return rows;
  }

  await walk('as it opens');

  const hud = document.getElementById('setting-companion-hud');
  hud.focus();
  await frames(2);
  await press('a');
  check(hud.getAttribute('aria-checked') === 'true' && hudRequests.length === 1 && hudRequests[0] === true,
    'A turns on the Companion HUD once');
  await press('a');
  check(hud.getAttribute('aria-checked') === 'false' && hudRequests.length === 2 && hudRequests[1] === false,
    'A turns off the Companion HUD once');


  // Everything shown: the access code, two paired devices, the self-test.
  document.getElementById('setting-web-network').setAttribute('aria-checked', 'true');
  document.getElementById('setting-web-code-row').hidden = false;
  window.dovahhubSetWebDevices([
    { id: 'a', name: 'Phone', seen: Date.now() / 1000, address: '192.168.1.20', actions: true },
    { id: 'b', name: 'Tablet', seen: 0, address: '', actions: false }
  ]);
  document.getElementById('selftest').hidden = false;
  await wait(100);
  await walk('with every row shown');

  // DHUB-203: as in the player's game, with only the story tab installed: the Station test's row is hidden, so Import
  // older wardrobe and rank choices is the last control and the Diagnostics list sits below it. Down walks every row,
  // and Down on Import then scrolls on to the end of the page, the highlight staying on Import.
  window.dovahhubSetModules(['story']);
  document.getElementById('selftest').hidden = true;
  window.dovahhubShowSuite(['DovahHub', 'Chronicle', 'DovahFollowerControl', 'DovahHeraldry', 'DovahHubKeepsakes', 'DovahMenu', 'DovahStable',
    'DovahWheel', 'DovahWorks', 'DovahDamage', 'DovahCamp', 'MiniPets', 'Magelight UI', 'PrismaUI', 'OStim'].map(n => ({ name: n, version: '1.0', status: 'Answers', state: 'present', suite: true })));
  await wait(100);
  const gameRows = await walk('as in the game, only the story tab installed');
  const importButton = document.getElementById('import-legacy-choices');
  check(gameRows[gameRows.length - 1].items.includes(importButton) && document.getElementById('setting-alchemy-probe').getClientRects().length === 0,
    'with the Station test hidden, Import older wardrobe and rank choices is the last control');
  const scroller = body;  // Settings scrolls in its body
  importButton.focus();
  await frames(2);
  const suiteList = document.getElementById('suite-rows');
  const below = () => suiteList.getBoundingClientRect().bottom > scroller.getBoundingClientRect().bottom + 1;
  if (below()) {
    let presses = 0, last = -1;
    while (scroller.scrollTop !== last && presses < 40) {
      last = scroller.scrollTop;
      await press('down');
      presses += 1;
      check(focused() === importButton, 'Down past the last control keeps the highlight on Import (press ' + presses + ')');
    }
    check(!below() && scroller.scrollTop + scroller.clientHeight >= scroller.scrollHeight - 2, 'Down past Import scrolls on until the whole Diagnostics list shows (' + presses + ' presses)');
  } else {
    check(true, 'the Diagnostics list already shows below Import at this window size');
  }
  await press('up');
  check(focused() !== importButton && rowOf(gameRows, focused()) === gameRows.length - 2, 'Up from Import, scrolled away, goes to the row above');
  window.dovahhubSetModules(null);
  document.getElementById('selftest').hidden = false;
  await wait(100);

  // DHUB-134: A on a dropdown opens its list on the current choice. Up and Down move in the list and change nothing; A
  // chooses (one change, the highlight back on the dropdown); B closes it with nothing changed. A closed dropdown is
  // never changed by the D-pad, and Down moves on from it.
  const theme = document.getElementById('setting-theme');
  const before = theme.value;
  let themeChanges = 0;
  theme.addEventListener('change', () => { themeChanges += 1; });
  for (const dir of ['left', 'right']) {
    theme.focus();
    await frames(2);
    await press(dir);
    check(theme.value === before && themeChanges === 0 && !menu(), dir + ' on the closed theme dropdown changes nothing');
  }
  theme.focus();
  await frames(2);
  await press('a');
  check(!!menu() && focused() && focused().classList.contains('wf-select-option') && focused().classList.contains('is-selected'),
    'A on the theme dropdown opens its list on the current theme, not ' + name(focused()));
  const options = Array.from(menu().querySelectorAll('.wf-select-option:not(:disabled)'));
  const towards = options.indexOf(focused()) < options.length - 1 ? 'down' : 'up';
  await press(towards);
  const picked = focused();
  check(picked && picked.classList.contains('wf-select-option') && !picked.classList.contains('is-selected') && theme.value === before && themeChanges === 0,
    towards + ' moves in the list and changes nothing yet');
  await press('a');
  const changed = theme.value;
  check(!menu() && theme.value === picked.dataset.value && changed !== before && themeChanges === 1 && focused() === theme,
    'A chooses: the theme changes once (' + before + ' to ' + changed + '), the list closes and the highlight is back on the dropdown');
  await press('down');
  check(focused() !== theme && theme.value === changed, 'Down then moves on to the next row and keeps the new theme');
  theme.focus();
  await frames(2);
  await press('a');
  await press(towards === 'down' ? 'up' : 'down');
  await press('b');
  check(!menu() && theme.value === changed && themeChanges === 1 && focused() === theme, 'B closes the list with nothing changed');
  await press('up');
  check(focused() !== theme && theme.value === changed, 'Up moves on to the row above');
  theme.value = before;
  theme.dispatchEvent(new Event('change', { bubbles: true }));

  // The port: A, then Right and Left step it. It's sent once, when it's left, not at every step
  // (each would restart the web server).
  const port = document.getElementById('setting-web-port');
  const was = Number(port.value);
  let sent = 0;
  port.addEventListener('change', () => { sent += 1; });
  port.focus();
  await frames(2);
  await press('a');
  await press('right');
  check(Number(port.value) === was + 1, 'A then Right steps the port up: ' + port.value);
  await press('right');
  check(Number(port.value) === was + 2 && sent === 0, 'stepping it sends nothing yet');
  await press('a');
  check(sent === 1 && Number(port.value) === was + 2, 'A again sends it once: ' + port.value);
  port.value = String(was);
  await press('a');
  await press('right');
  await press('left');
  check(Number(port.value) === was, 'Left steps it back: ' + port.value);
  await press('down');
  check(focused() !== port && Number(port.value) === was && sent === 1, 'Down moves on from the port; back where it was, nothing more is sent');

  // A tick: A turns it over and leaves the highlight on it.
  const tick = document.getElementById('setting-auto-portraits');
  const ticked = tick.getAttribute('aria-checked');
  tick.focus();
  await frames(2);
  await press('a');
  check(tick.getAttribute('aria-checked') !== ticked && focused() === tick, 'A turns a tick over');
  await press('a');
  check(tick.getAttribute('aria-checked') === ticked, 'A again turns it back');

  // ---- DHUB-122: every Integrations module page goes by rows too: Down from the top visits every row, one press
  // each, and Up walks back to the tab. Follower Control's own settings (its labels, notes and choices), whose wide
  // "Relax in safe places" dropdown sat over narrow ones, and pages with every control type. ----
  const choice = (key, label, opts, value, note) => ({ key, label, note, type: 'choice', options: opts.map(o => ({ value: o[0], label: o[1] })), value: value || opts[0][0] });
  const range = (key, label, min, max, step, value, note) => ({ key, label, note, type: 'range', min, max, step, value });
  const toggle = (key, label, value, note) => ({ key, label, note, type: 'toggle', value });
  const onOff = [['On', 'On'], ['Off', 'Off']];
  const follower = [
    choice('interface.language', 'Language', [['en', 'English'], ['fr', 'Fran\u00e7ais'], ['de', 'Deutsch']], 'en', 'Changes DFC text immediately. Names and spoken audio keep their original language. Translations other than English are machine translations; corrections welcome.'),
    range('party.softcap', 'Most companions at once', 1, 10, 1, 4),
    choice('party.protection', 'Protection while in the party', [['None', 'None'], ['Protected', 'Protected: only you can kill them'], ['Essential', 'Essential: nobody can']], 'Protected'),
    choice('party.recruitanyone', 'Recruit anyone', onOff, 'Off', 'Lets you ask almost anyone to join. It can break quests, shops and scenes; use at your own risk.'),
    choice('leveling.mode', "Companions' level", [['Off', 'Their own'], ['Follow', 'Follow your level']], 'Off', 'Only for named companions; generic NPCs keep their own.'),
    range('leveling.offset', 'Levels above or below yours', -10, 10, 1, 0),
    range('leveling.maxlevel', 'Highest level', 0, 100, 5, 0, '0: no limit.'),
    range('travel.catchupdistance', 'Catch up when this far behind', 1024, 12288, 512, 4096, 'Game units; about 70 to a meter.'),
    range('travel.catchupseconds', 'Seconds behind before they catch up', 1, 15, 1, 5),
    toggle('travel.guestcatchup', 'Catch up custom followers', true, 'Recovers known companions left behind. Scenes and active fights are left alone.'),
    toggle('travel.summonwaiting', 'Summon waiting followers', false, 'Summon Followers normally calls only those following. Include waiting companions; followers sent home stay there.'),
    range('travel.reststopseconds', 'Seconds standing still before a rest stop', 4, 60, 2, 12),
    choice('travel.safeplacebreaks', 'Relax in safe places', [['Off', 'Off'], ['Homes', 'Your homes'], ['Inns', 'Homes and inns'], ['Towns', 'Homes, inns and town buildings']], 'Towns',
      'In your homes, inns or town buildings the party takes a break until you leave. Never in dungeons.'),
    choice('travel.guestspacing', 'Spacing for custom followers', onOff, 'On', 'Applies movement offsets without importing them. Turn off if their own movement scripts conflict.'),
    choice('riding.enabled', 'Ride with you', onOff, 'On', 'Followers given a horse in DovahStable mount and dismount when you do.'),
    choice('riding.ridercombat', 'Riders in a fight', [['Dismount', 'Dismount to fight'], ['Stay', 'Fight from the saddle']], 'Dismount'),
    { key: 'hotkeys.panel', label: 'Party panel key', note: 'Like Alt+K, Shift+F5 or None.', type: 'text', max: 24, value: 'Alt+K' },
    { key: 'hotkeys.wheel', label: 'Command wheel key', type: 'text', max: 24, value: 'None' }];
  // Every other control type, in mixed widths: a button, a status, a key binding, narrow and very wide choices.
  const mixed = [
    toggle('enabled', 'Enabled', true),
    choice('mode', 'Mode', [['a', 'A'], ['b', 'Everything in every hold, town, camp and dungeon you have ever been to']], 'b', 'A very wide choice above narrow ones.'),
    range('size', 'Size', 1, 5, 1, 3),
    { key: 'rebuild', label: 'Rebuild the list', type: 'button', text: 'Rebuild' },
    { key: 'state', label: 'Status', type: 'status', value: 'Ready' },
    { key: 'summon', label: 'Call your pet', type: 'binding' },
    choice('pace', 'Pace', [['slow', 'Slow'], ['fast', 'Fast']], 'slow'),
    { key: 'name', label: 'Name', type: 'text', max: 40, value: 'Pet' },
    toggle('last', 'Last', false)];
  window.dovahhubModuleCall = raw => { const c = JSON.parse(raw); setTimeout(() => window.dovahhubModuleReply(c.token, {}), 5); };
  const moduleInfo = (id, title, settings) => ({ id, tab: '', pageDir: '', version: '1.0.0', registered: true, pageOnly: false, settings: { title, settings } });
  window.dovahhubSetModules(['follower', 'mixed', 'small'], [moduleInfo('follower', 'Dovah Follower Control', follower),
    moduleInfo('mixed', 'Mixed controls', mixed), moduleInfo('small', 'Small', [toggle('one', 'One', true), choice('two', 'Two', onOff)])]);
  await wait(100);
  async function walkModule(id) {
    const tab = document.querySelector('.hearth-route-tab[data-route="module-' + id + '"]');
    check(!!tab, id + ': its Integrations tab is there');
    tab.click();
    await wait(150);
    const page = document.querySelector('[data-route-panel="module-' + id + '"]');
    const scroller = page.querySelector('.wf-module-settings').closest('.hearth-panel') || page;
    const list = Array.from(page.querySelectorAll('button,input,select,textarea,a[href],[tabindex],[data-meridian-focusable]')).filter(e => {
      if (e.tabIndex < 0 || e.matches(':disabled,[aria-disabled=true]') || e.closest('[hidden],[inert],[aria-hidden=true]')) return false;
      return getComputedStyle(e).visibility !== 'hidden' && e.getClientRects().length > 0;
    });
    const at = e => { const r = e.getBoundingClientRect(); return { top: r.top + scroller.scrollTop, bottom: r.bottom + scroller.scrollTop }; };
    const rows = [];
    list.map(e => ({ e, r: at(e) })).sort((a, b) => a.r.top - b.r.top).forEach(({ e, r }) => {
      const row = rows.find(x => r.top < x.bottom - 2 && r.bottom > x.top + 2);
      if (row) { row.items.push(e); row.top = Math.min(row.top, r.top); row.bottom = Math.max(row.bottom, r.bottom); }
      else rows.push({ top: r.top, bottom: r.bottom, items: [e] });
    });
    check(rows.length >= 2, id + ': its page has rows (' + rows.length + ')');
    const rowName = el => { const row = el && el.closest('.hearth-setting-row'); return row ? row.querySelector('b').textContent : name(el); };
    rows[0].items[0].focus();
    await frames(2);
    for (let i = 1; i < rows.length; i++) {
      const from = focused();
      await press('down');
      check(rowOf(rows, focused()) === i, id + ': Down from ' + rowName(from) + ' (row ' + (i - 1) + ') lands on row ' + i + ' (' + rowName(rows[i].items[0]) + '), not ' + rowName(focused()));
    }
    const last = focused();
    await press('down');
    check(focused() === last, id + ': Down on the last row stays put');
    for (let i = rows.length - 2; i >= 0; i--) {
      const from = focused();
      await press('up');
      check(rowOf(rows, focused()) === i, id + ': Up from ' + rowName(from) + ' (row ' + (i + 1) + ') lands on row ' + i + ', not ' + rowName(focused()));
    }
    await press('up');
    check(focused() && focused().classList.contains('hearth-route-tab'), id + ': Up from the first row goes to the tab bar, not ' + name(focused()) + ' ' + (focused() ? focused().outerHTML.slice(0, 120) : ''));
    return page;
  }
  const followerPage = await walkModule('follower');
  await walkModule('mixed');
  await walkModule('small');
  // DHUB-134, the 17 Nov report: "Relax in safe places" (on its last choice) opens with A, the pad moves in its list,
  // A chooses and the setting is sent once with the chosen value; B sends nothing; closed, Down and Up move past it.
  const sentSettings = [];
  const answer = window.dovahhubModuleCall;
  window.dovahhubModuleCall = raw => { const c = JSON.parse(raw); if (c.module === 'follower' && c.request === 'setting') sentSettings.push(c.payload); answer(raw); };
  document.querySelector('.hearth-route-tab[data-route="module-follower"]').click();
  await wait(100);
  const relax = Array.from(followerPage.querySelectorAll('.hearth-setting-row')).find(r => r.querySelector('b').textContent === 'Relax in safe places').querySelector('[data-choice]');
  const rowAt = () => focused() && focused().closest('.hearth-setting-row') ? focused().closest('.hearth-setting-row').querySelector('b').textContent : name(focused());
  const shown = () => relax.options[relax.selectedIndex].textContent;
  relax.focus();
  await frames(2);
  await press('down');
  check(rowAt() === 'Spacing for custom followers' && shown() === 'Homes, inns and town buildings' && sentSettings.length === 0,
    'Down from the closed Relax in safe places: Spacing for custom followers, and nothing changed or sent');
  await press('up');
  check(focused() === relax, 'Up comes back to it');
  await press('a');
  check(!!menu() && focused() && focused().textContent === 'Homes, inns and town buildings', 'A opens its list on the current choice');
  await press('up');
  check(focused().textContent === 'Homes and inns' && shown() === 'Homes, inns and town buildings' && sentSettings.length === 0, 'Up moves in the list; nothing sent yet');
  await press('a');
  await wait(30);
  check(!menu() && shown() === 'Homes and inns' && focused() === relax, 'A chooses Homes and inns and the list closes, the highlight on Relax');
  check(sentSettings.length === 1 && sentSettings[0].key === 'travel.safeplacebreaks' && sentSettings[0].value === 'Inns',
    'the setting is sent once, as Inns: ' + JSON.stringify(sentSettings));
  await press('a');
  await press('down');
  await press('b');
  check(!menu() && shown() === 'Homes and inns' && sentSettings.length === 1 && focused() === relax, 'A, Down, B: closed, unchanged, nothing sent');
  await press('up');
  check(rowAt() === 'Seconds standing still before a rest stop', 'and Up leaves it for the row above');
  window.dovahhubModuleCall = answer;
  window.setTimeout = realSetTimeout;
  return checks;
};
