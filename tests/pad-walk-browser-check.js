// node tests/module-host-browser-check.js --check tests/pad-walk-browser-check.js
// DHUB-135 (TEAM-RULES, 17 Nov): each page's tests walk the whole page with pad input, past every control. On every
// DovahHub tab, from each control the D-pad is pressed each way (fed as the game feeds it, __dovahhubPad), and where the
// highlight lands is followed until nothing new is reached:
// - every control a player can use on the tab is reached;
// - no control holds the highlight: from each one at least one press leaves it, when the tab has more than one;
// - walking changes nothing: no input or change event, no setting saved, no dropdown list opened (A is never pressed).
// Simulated native; each tab as it shows with no game data.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const frames = n => new Promise(resolve => { let count = 0; (function tick() { if (++count > n) resolve(); else requestAnimationFrame(tick); })(); });
  const BUTTON = { up: 0x0001, down: 0x0002, left: 0x0004, right: 0x0008 };
  const feed = mask => window.__dovahhubPad(mask, 0, 0, 0, 0, 0, 0);
  const realSetTimeout = window.setTimeout;
  window.setTimeout = function (fn, ms) { return realSetTimeout.apply(window, [fn, ms === 380 ? 600000 : ms].concat(Array.prototype.slice.call(arguments, 2))); };
  async function press(name) { feed(BUTTON[name]); await frames(2); feed(0); await frames(3); }
  const marked = () => document.querySelector('[data-meridian-focused]');
  const highlight = el => { el.focus({ preventScroll: true }); el.dispatchEvent(new FocusEvent('focusin', { bubbles: true })); };
  const label = el => el.id || el.dataset.meridianId || el.getAttribute('aria-label') || (el.textContent || '').trim().slice(0, 30) || el.tagName;

  await DovahHubI18n.setLanguage('en', false);
  window.dovahhubSetSettings({ language: 'en', controllerAvailable: true, controllerEnabled: true, openModifier: 'leftShoulder', openButton: 'south', theme: 'skyrim', museumTab: true, museumAvailable: true, modules: [] });
  feed(0);
  await frames(6);
  // Walking changes nothing.
  let changes = 0, saves = 0;
  const count = () => { changes += 1; };
  document.addEventListener('input', count, true);
  document.addEventListener('change', count, true);
  Object.keys(window).filter(k => /^dovahhub(Set|Save)[A-Z]/.test(k) && !/^dovahhubSet(Settings|People|Companions|Inventory|Stats|Story|Family|Modules|PlayerOutfits|WebDevices|Loot|Crafting|Ledger|Museum|Wheels|Homes)$/.test(k) && typeof window[k] === 'function')
    .forEach(k => { const real = window[k]; window[k] = function () { saves += 1; return real.apply(this, arguments); }; });

  const controls = panel => Array.from(panel.querySelectorAll('button,input,select,textarea,a[href],[tabindex],[data-meridian-focusable]')).filter(e => {
    if (e.tabIndex < 0 || e.matches(':disabled,[aria-disabled=true]') || e.closest('[hidden],[inert],[aria-hidden=true]')) return false;
    const r = e.getBoundingClientRect();
    return getComputedStyle(e).visibility !== 'hidden' && r.width > 0 && r.height > 0;
  });
  const tabs = Array.from(document.querySelectorAll('.hearth-route-tab')).filter(t => !t.hidden && !t.classList.contains('hearth-route-tab--inert'));
  check(tabs.length >= 20, 'DovahHub\'s tabs (' + tabs.length + ')');
  let walked = 0, reachedAll = 0;
  for (const tab of tabs) {
    const route = tab.dataset.route;
    const group = document.querySelector('.wf-nav-group[data-group="' + tab.dataset.group + '"]');
    if (group) group.click();
    if (tab.getAttribute('aria-selected') !== 'true') tab.click();
    await wait(150);
    const panel = document.querySelector('[data-route-panel="' + route + '"]');
    if (!panel || panel.hidden) continue;
    const all = controls(panel);
    if (!all.length) continue;
    walked += 1;
    const reached = new Set([all[0]]), queue = [all[0]], stuck = [];
    let presses = 0;
    while (queue.length && presses < 400) {
      const from = queue.shift();
      if (!document.contains(from) || !controls(panel).includes(from)) continue;
      let left = false;
      for (const dir of ['down', 'up', 'right', 'left']) {
        highlight(from);
        await frames(1);
        await press(dir);
        presses += 1;
        const at = marked();
        if (at && at !== from) left = true;
        if (at && panel.contains(at) && !reached.has(at) && controls(panel).includes(at)) { reached.add(at); queue.push(at); }
        check(!document.querySelector('.wf-select-menu'), route + ': ' + dir + ' from ' + label(from) + ' opens no list');
      }
      if (!left && all.length > 1) stuck.push(label(from));
    }
    check(!stuck.length, route + ': no control holds the highlight (' + stuck.join(', ') + ')');
    const missed = controls(panel).filter(e => !reached.has(e));
    check(!missed.length, route + ': the pad reaches every control (' + reached.size + ' of ' + controls(panel).length + '; missed ' + missed.map(label).slice(0, 8).join(', ') + ')');
    reachedAll += 1;
  }
  check(walked >= 15 && reachedAll === walked, 'walked ' + walked + ' tabs, every control reached on each');
  check(changes === 0 && saves === 0, 'walking changed nothing (' + changes + ' input/change events, ' + saves + ' saves)');
  window.setTimeout = realSetTimeout;
  return checks;
};
