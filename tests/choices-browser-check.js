// node tests/module-host-browser-check.js --check tests/choices-browser-check.js
// DHUB-134: DovahHub's one list for every choice (web/dropdowns.js). A dropdown on DovahHub's own pages and an add-on
// page's DovahHubChoices.button work the same by pad, mouse and keyboard: the list opens, moving in it changes nothing,
// one choice makes one change, closing makes none, and a closed dropdown never changes under the D-pad, the arrows or a
// typed letter. The pad is fed the way the game feeds it (__dovahhubPad). Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const frames = n => new Promise(resolve => { let count = 0; (function tick() { if (++count > n) resolve(); else requestAnimationFrame(tick); })(); });
  const BUTTON = { up: 0x0001, down: 0x0002, left: 0x0004, right: 0x0008, a: 0x1000, b: 0x2000 };
  const feed = mask => window.__dovahhubPad(mask, 0, 0, 0, 0, 0, 0);
  const realSetTimeout = window.setTimeout;
  window.setTimeout = function (fn, ms) { return realSetTimeout.apply(window, [fn, ms === 380 ? 600000 : ms].concat(Array.prototype.slice.call(arguments, 2))); };
  async function press(name) { feed(BUTTON[name]); await frames(2); feed(0); await frames(4); }
  const key = (target, k, extra) => target.dispatchEvent(new KeyboardEvent('keydown', Object.assign({ key: k, bubbles: true, cancelable: true }, extra || {})));
  const menu = () => document.querySelector('.wf-select-menu');
  // While a list is open its own navigation scope marks the option, and the dropdown keeps its parent scope's mark.
  const focused = () => (menu() && menu().querySelector('[data-meridian-focused]')) || document.querySelector('[data-meridian-focused]');

  check(window.DovahHubChoices && window.DovahHubChoices.version === 3 && Object.isFrozen(window.DovahHubChoices), 'DovahHubChoices is there for add-on pages, version 3, frozen');
  await DovahHubI18n.setLanguage('en', false);
  window.dovahhubSetSettings({ language: 'en', controllerAvailable: true, controllerEnabled: true, openModifier: 'leftShoulder', openButton: 'south', theme: 'skyrim' });
  feed(0);
  await frames(6);

  // ---- An add-on page's button (DovahHubChoices.button), on a module tab. ----
  window.dovahhubModuleCall = raw => { const c = JSON.parse(raw); setTimeout(() => window.dovahhubModuleReply(c.token, {}), 5); };
  window.dovahhubSetModules(['addon'], [{ id: 'addon', tab: '', pageDir: '', version: '1.0.0', registered: true, pageOnly: false,
    settings: { title: 'Add-on', settings: [{ key: 'first', label: 'First', type: 'toggle', value: true }] } }]);
  await wait(100);
  document.querySelector('.hearth-route-tab[data-route="module-addon"]').click();
  await wait(150);
  const page = document.querySelector('[data-route-panel="module-addon"]');
  const chosen = [];
  const safe = window.DovahHubChoices.button({ label: 'Relax in safe places', value: 'Towns',
    choices: [{ value: 'Off', label: 'Off' }, { value: 'Homes', label: 'Your homes' }, { value: 'Inns', label: 'Homes and inns' }, { value: 'Towns', label: 'Homes, inns and town buildings' }],
    onChoose: value => chosen.push(value) });
  const host = page.querySelector('.wf-module-settings') || page;
  host.appendChild(safe);
  await frames(2);
  check(safe.tagName === 'BUTTON' && safe.textContent === 'Homes, inns and town buildings' && safe.dataset.value === 'Towns' && safe.getAttribute('aria-haspopup') === 'listbox',
    'button(): a button showing the current choice');
  safe.focus();
  await frames(2);
  for (const dir of ['left', 'right']) {
    safe.focus();
    await frames(2);
    await press(dir);
    check(!menu() && chosen.length === 0 && safe.dataset.value === 'Towns', dir + ' on the closed button changes nothing');
  }
  safe.focus();
  await frames(2);
  await press('a');
  check(!!menu() && focused() && focused().textContent === 'Homes, inns and town buildings' && focused().getAttribute('aria-selected') === 'true', 'A opens the list on the current choice');
  await press('up');
  await press('up');
  check(focused().textContent === 'Your homes' && chosen.length === 0, 'Up twice moves to Your homes; nothing chosen yet');
  await press('a');
  check(!menu() && chosen.join() === 'Homes' && safe.textContent === 'Your homes' && focused() === safe, 'A chooses it: onChoose once, the button shows it, the highlight back on it');
  await press('a');
  await press('a');
  check(!menu() && chosen.length === 1, 'A on the current choice closes the list without calling onChoose');
  await press('a');
  await press('down');
  await press('b');
  check(!menu() && chosen.length === 1 && safe.dataset.value === 'Homes' && focused() === safe, 'B closes it unchanged');
  safe.setChoice('Off');
  check(safe.textContent === 'Off' && chosen.length === 1, 'setChoice() shows another value without calling onChoose');

  // Mouse: a click opens it, a click on a choice chooses; a press outside closes it unchanged.
  safe.click();
  check(!!menu(), 'a click opens the list');
  document.body.dispatchEvent(new MouseEvent('mousedown', { bubbles: true, cancelable: true }));
  check(!menu() && chosen.length === 1, 'a press outside closes it, nothing chosen');
  safe.click();
  Array.from(menu().children).find(o => o.textContent === 'Homes and inns').click();
  check(!menu() && chosen.join() === 'Homes,Inns', 'a click on a choice chooses it');
  // The public open() with any owner, and the list going when its owner does.
  safe.click();
  safe.remove();
  await wait(20);
  check(!menu(), 'the list closes when its owner is redrawn away');

  // Version 2: onClose({ chosen }) once per close, however it closes, the owner's open state already cleared; before
  // onChoose when a choice closed it.
  const owner = document.createElement('button');
  owner.type = 'button';
  host.appendChild(owner);
  const events = [];
  const two = [{ value: 'a', label: 'A' }, { value: 'b', label: 'B' }];
  const openIt = () => window.DovahHubChoices.open(owner, two, 'a', v => events.push('choose ' + v),
    { onClose: info => events.push('close ' + info.chosen + ' ' + owner.classList.contains('is-open') + ' ' + owner.getAttribute('aria-expanded')) });
  openIt();
  check(owner.classList.contains('is-open') && owner.getAttribute('aria-expanded') === 'true' && events.length === 0, 'open() marks its owner open; nothing called yet');
  Array.from(menu().children).find(o => o.textContent === 'B').click();
  check(events.join('|') === 'close true false false|choose b', 'a different choice: onClose({ chosen: true }) with the owner cleared, then onChoose: ' + events.join('|'));
  events.length = 0;
  openIt();
  Array.from(menu().children).find(o => o.textContent === 'A').click();
  check(events.join('|') === 'close false false false', 'the current choice: onClose({ chosen: false }) only');
  events.length = 0;
  openIt();
  key(document.activeElement, 'Escape');
  openIt();
  owner.focus();
  await frames(2);
  openIt();
  await press('b');
  openIt();
  document.body.dispatchEvent(new MouseEvent('mousedown', { bubbles: true, cancelable: true }));
  openIt();
  window.DovahHubChoices.close();
  openIt();
  owner.remove();
  await wait(20);
  check(events.length === 6 && events.every(e => e === 'close false false false'),
    'Escape, B, a press outside, close(), and the owner going: onClose once each, nothing chosen: ' + events.join('|'));
  check(!window.DovahHubChoices.isOpen(), 'and nothing is left open');

  // ---- DHUB-135: DovahHub's own dropdowns are buttons, never a native <select>; the theme on Settings. ----
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  await wait(150);
  check(document.querySelectorAll('select').length === 0, 'DovahHub draws no native <select> anywhere (17 Nov rule)');
  check(document.querySelectorAll('button[data-choice]').length >= 15, 'its dropdowns are buttons (' + document.querySelectorAll('button[data-choice]').length + ')');
  const themeButton = document.getElementById('setting-theme');
  // What it shows (its options sit hidden inside it, so textContent has them too).
  const shownOf = b => b.querySelector('.wf-choice-button__label').textContent;
  check(themeButton.tagName === 'BUTTON' && themeButton.getAttribute('aria-haspopup') === 'listbox' && themeButton.options.length >= 5 &&
    themeButton.value === themeButton.selectedOptions[0].value && shownOf(themeButton) === themeButton.selectedOptions[0].textContent,
    'the theme dropdown has a select\'s value, options and label');
  const themeBefore = themeButton.value;
  let themeChanges = 0;
  themeButton.addEventListener('change', () => { themeChanges += 1; });
  themeButton.value = 'skyrim-blue';
  check(themeButton.value === 'skyrim-blue' && shownOf(themeButton) === themeButton.options.find(o => o.value === 'skyrim-blue').textContent && themeChanges === 0,
    'a value set from script shows at once, with no change event (as a select)');
  themeButton.value = themeBefore;
  themeButton.click();
  check(!!menu() && document.activeElement.classList.contains('is-selected') && document.activeElement.dataset.value === themeBefore, 'a click (Enter, Space, A) opens its list on the current choice');
  key(document.activeElement, 'ArrowDown');
  check(themeButton.value === themeBefore && themeChanges === 0, 'Down moves in the list and changes nothing');
  key(document.activeElement, 'Escape');
  check(!menu() && themeButton.value === themeBefore && document.activeElement === themeButton, 'Escape closes it unchanged, focus back on it');
  themeButton.click();
  key(document.activeElement, 'ArrowDown');
  const themeNext = document.activeElement.dataset.value;
  key(document.activeElement, 'Enter');
  check(!menu() && themeChanges === 1 && themeButton.value === themeNext && themeNext !== themeBefore &&
    shownOf(themeButton) === themeButton.selectedOptions[0].textContent, 'Down, Enter chooses the next one: one change event, the new label');
  themeButton.click();
  themeButton.click();
  check(!menu() && themeChanges === 1, 'a second click closes the list unchanged');
  // Options made and remade from script, as the pages do: appendChild, replaceChildren, optgroups.
  const made = window.DovahHubChoices.create();
  const option = (value, text) => { const o = document.createElement('option'); o.value = value; o.textContent = text; return o; };
  made.appendChild(option('a', 'Apple'));
  made.appendChild(option('b', 'Birch'));
  check(made.tagName === 'BUTTON' && made.value === 'a' && made.options.length === 2 && shownOf(made) === 'Apple', 'create(): the first option shows until one is chosen');
  made.value = 'b';
  check(made.selectedIndex === 1 && shownOf(made) === 'Birch', 'value picks by option value');
  made.value = 'nothing';
  check(made.value === '' && made.selectedIndex === -1 && shownOf(made) === '', 'a value no option has leaves it empty, as a select');
  made.replaceChildren();
  const group = document.createElement('optgroup');
  group.label = 'Trees';
  group.appendChild(option('c', 'Cedar'));
  made.append(option('d', 'Daisy'), group);
  check(made.options.length === 2 && made.value === 'd', 'replaceChildren then append: the new options, the first shown');
  themeButton.parentNode.appendChild(made);
  made.click();
  const header = menu() && menu().querySelector('[data-group]');
  check(header && header.disabled && header.textContent === 'Trees', 'an optgroup is a header in the list, not a choice');
  key(document.activeElement, 'Escape');
  made.remove();
  themeButton.value = themeBefore;
  themeButton.dispatchEvent(new Event('change', { bubbles: true }));

  // ---- DHUB-134: an add-on page's own native <select> still opens the list, by keyboard and mouse. ----
  const select = document.createElement('select');
  ['One', 'Two', 'Three', 'Four'].forEach(text => select.appendChild(option(text.toLowerCase(), text)));
  themeButton.parentNode.appendChild(select);
  const theme = 0;
  let changes = 0;
  select.addEventListener('change', () => { changes += 1; });
  select.selectedIndex = 0;
  select.focus();
  for (const k of ['ArrowDown', 'ArrowRight', 'End', 'q', 'P']) {
    const ok = key(select, k);
    check(!ok && select.selectedIndex === 0 && changes === 0 && !menu(), k + ' on the closed dropdown changes nothing');
  }
  key(select, 'Enter');
  check(!!menu() && document.activeElement.classList.contains('wf-select-option') && document.activeElement.classList.contains('is-selected'), 'Enter opens its list on the current choice');
  key(document.activeElement, 'ArrowDown');
  key(document.activeElement, 'ArrowDown');
  check(select.selectedIndex === 0 && changes === 0, 'arrows move in the list and change nothing');
  key(document.activeElement, 'Escape');
  check(!menu() && select.selectedIndex === 0 && changes === 0 && document.activeElement === select, 'Escape closes it unchanged, focus back on the dropdown');
  key(select, ' ');
  key(document.activeElement, 'ArrowDown');
  key(document.activeElement, 'Enter');
  check(!menu() && select.selectedIndex === 1 && changes === 1, 'Space, Down, Enter chooses the next one: one change');
  select.dispatchEvent(new MouseEvent('mousedown', { bubbles: true, cancelable: true }));
  check(!!menu(), 'a press on the dropdown opens its list');
  Array.from(menu().children)[2].click();
  check(!menu() && select.selectedIndex === 2 && changes === 2, 'a click on a choice chooses it: one more change');
  select.dispatchEvent(new MouseEvent('mousedown', { bubbles: true, cancelable: true }));
  select.dispatchEvent(new MouseEvent('mousedown', { bubbles: true, cancelable: true }));
  check(!menu() && changes === 2, 'a second press on it closes the list unchanged');
  select.selectedIndex = theme;
  select.remove();
  window.setTimeout = realSetTimeout;
  return checks;
};
