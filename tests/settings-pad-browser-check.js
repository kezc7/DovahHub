// node tests/module-host-browser-check.js --check tests/settings-pad-browser-check.js
// DHUB-113: on Settings, the D-pad's Up and Down always move to the next or previous row, whatever
// control is highlighted, and Left and Right stay in their row (or change a value after A). The pad
// is fed the way the game feeds it (__dovahhubPad), so the whole path runs: the poll, the page's own
// navigation and the controller's default handling. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const frames = n => new Promise(resolve => { let count = 0; (function tick() { if (++count > n) resolve(); else requestAnimationFrame(tick); })(); });
  const BUTTON = { up: 0x0001, down: 0x0002, left: 0x0004, right: 0x0008, a: 0x1000 };
  const feed = mask => window.__dovahhubPad(mask, 0, 0, 0, 0, 0, 0);
  async function press(name) {
    feed(BUTTON[name]);
    await frames(4);
    feed(0);
    await frames(4);
  }
  const focused = () => document.querySelector('[data-meridian-focused]');
  const name = el => !el ? 'nothing' : el.id || el.dataset.station || el.dataset.screen || el.getAttribute('aria-label') || el.textContent.trim().slice(0, 30) || el.className;

  await DovahHubI18n.setLanguage('en', false);
  // As the game sends it with a pad in use, so the controller rows are live.
  window.dovahhubSetSettings({ language: 'en', controllerAvailable: true, controllerEnabled: true, openModifier: 'leftShoulder', openButton: 'south', theme: 'skyrim' });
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

  // A, then Left and Right change a dropdown; Down ends that and moves on.
  const theme = document.getElementById('setting-theme');
  const before = theme.value;
  theme.focus();
  await frames(2);
  await press('a');
  await press('right');
  const changed = theme.value;
  check(changed !== before, 'A then Right changes the theme (' + before + ' to ' + changed + ')');
  await press('down');
  check(focused() !== theme && theme.value === changed, 'Down after changing the theme moves to the next row and keeps the new theme');
  theme.focus();
  await frames(2);
  await press('a');
  await press('left');
  check(theme.value === before, 'A then Left puts the theme back');
  await press('up');
  check(focused() !== theme && theme.value === before, 'Up while changing the theme moves to the row above');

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
  return checks;
};
