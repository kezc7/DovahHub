// node tests/module-host-browser-check.js --check tests/party-card-settings-browser-check.js
// DHUB-221: Settings › People › Party card, walked with the pad as the game feeds it (__dovahhubPad): Set up opens the
// page, a switch, a list and a slider each save one key of [CompanionHUD], B leaves a slider before it leaves the page,
// and settings sent again are read back into every control. Then Move and size: its keys and pad buttons, Enter and A
// save the place, Esc and B leave it as it was, Escape never closes DovahHub from it, and opened by the card's key it
// closes DovahHub again after. Simulated native only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const frames = n => new Promise(resolve => { let count = 0; (function tick() { if (++count > n) resolve(); else requestAnimationFrame(tick); })(); });
  const BUTTON = { up: 0x0001, down: 0x0002, left: 0x0004, right: 0x0008, start: 0x0010, lb: 0x0100, rb: 0x0200, a: 0x1000, b: 0x2000, x: 0x4000, y: 0x8000 };
  const feed = mask => window.__dovahhubPad(mask, 0, 0, 0, 0, 0, 0);
  const realSetTimeout = window.setTimeout;
  window.setTimeout = function (fn, ms) { return realSetTimeout.apply(window, [fn, ms === 380 ? 600000 : ms].concat(Array.prototype.slice.call(arguments, 2))); };
  async function press(name) {
    feed(BUTTON[name]);
    await frames(2);
    feed(0);
    await frames(4);
  }
  const key = (name, extra) => document.body.dispatchEvent(new KeyboardEvent('keydown', Object.assign({ key: name, bubbles: true, cancelable: true }, extra || {})));
  const focused = () => (document.querySelector('.wf-select-menu') && document.querySelector('.wf-select-menu [data-meridian-focused]')) || document.querySelector('[data-meridian-focused]');

  const sent = [];
  const closes = [];
  window.dovahhubSetCompanionHud = () => {};
  window.dovahhubSetPartyCard = raw => sent.push(JSON.parse(raw).changes);
  window.dovahhubPartyCardState = () => {};
  window.dovahhubClose = reason => closes.push(reason);
  const partyCard = { Anchor: 'topLeft', OffsetX: '0.0250', OffsetY: '0.1200', Scale: '110', Layout: 'vertical', Opacity: '90', Show: 'always',
    FadeWhenIdle: 'false', ShowYourself: 'false', Summons: 'true', Mounts: 'true', AwayMembers: 'true', Size: 'auto', MostRows: '8', Portraits: 'true',
    Level: 'true', CombatState: 'true', LowHealthWarning: 'true', LowHealthPercent: '25', Direction: 'true', DamageLine: 'true', Key: '0' };
  const settings = extra => window.dovahhubSetSettings(Object.assign({ companionHudAvailable: true, companionHud: true, language: 'en', controllerAvailable: true,
    controllerEnabled: true, openModifier: 'leftShoulder', openButton: 'south', openKey: 0x31, theme: 'skyrim', partyCardDamage: true, partyCard: partyCard }, extra || {}));
  await DovahHubI18n.setLanguage('en', false);
  settings();
  feed(0);
  await frames(6);
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  await wait(200);

  const page = document.getElementById('party-card-page');
  const setUp = document.querySelector('.pcs-setup');
  setUp.focus();
  setUp.dispatchEvent(new FocusEvent('focusin', { bubbles: true }));
  await frames(2);
  await press('a');
  check(!page.hidden && document.querySelector('[data-route-panel="settings"] .hearth-settings-panel').hidden && !document.getElementById('party-card-side').hidden,
    'A on Set up opens the party card page and its side panel');
  const rowTitle = el => el.closest('.hearth-setting-row').querySelector('b').textContent;
  check(rowTitle(focused()) === 'Show party card', 'the page opens on its switch');
  const titles = Array.from(page.querySelectorAll('.hearth-setting-row b')).map(b => b.textContent);
  check(['Show party card', 'Move and size', 'Layout', 'Scale', 'Opacity', 'Show', 'Fade when idle', 'Show or hide key', 'Show yourself', 'Summons', 'Mounts',
    'Away members', 'Size', 'Most rows', 'Portraits', 'Level', 'Combat state', 'Low-health warning', 'Direction and distance', 'Damage line'].every(t => titles.includes(t)),
    'every setting of the design has its row');
  const control = title => { const row = Array.from(page.querySelectorAll('.hearth-setting-row')).find(r => r.querySelector('b').textContent === title); return row.querySelector('input,button'); };
  check(control('Scale').value === '110' && control('Layout').textContent === 'Vertical' && control('Summons').getAttribute('aria-checked') === 'true',
    'the controls show the settings native sent');
  check(document.querySelector('.pcs-preview .pc') && document.querySelector('.pcs-preview .pc-name').textContent === 'Lydia',
    'with no party the preview draws a sample one');

  // a switch, with the pad
  const summons = control('Summons');
  summons.focus(); summons.dispatchEvent(new FocusEvent('focusin', { bubbles: true }));
  await frames(2);
  await press('a');
  check(sent.length === 1 && sent[0].Summons === 'false', 'A on a switch saves that one key');
  // a list, with the pad: A opens it, Down, A chooses
  const show = control('Show');
  show.focus(); show.dispatchEvent(new FocusEvent('focusin', { bubbles: true }));
  await frames(2);
  await press('a');
  check(!!document.querySelector('.wf-select-menu'), 'A on a list opens it');
  await press('down');
  await press('a');
  await wait(50);
  check(sent.length === 2 && sent[1].Show === 'combat', 'a choice from the list saves that one key');
  // a slider: A starts changing it, Right steps it, B stops, and B again goes back
  const scale = control('Scale');
  scale.focus(); scale.dispatchEvent(new FocusEvent('focusin', { bubbles: true }));
  await frames(2);
  await press('a');
  await press('right');
  check(sent.length === 3 && sent[2].Scale === '115', 'Right on a slider being changed saves the next step');
  await press('b');
  check(!page.hidden, 'B first stops changing the slider, and stays on the page');
  await press('b');
  check(page.hidden && focused() === setUp && closes.length === 0, 'B again goes back to Settings, to Set up, and DovahHub stays open');

  // read back: what native sends next is what every control shows
  Object.assign(partyCard, { Layout: 'horizontal', Scale: '140', Key: '35', DamageLine: 'false', ShowYourself: 'true' });
  settings({ partyCardDamage: false, loadoutKeys: [35, 36, 37] });
  setUp.click();
  await frames(2);
  check(control('Layout').textContent === 'Horizontal' && control('Scale').value === '140' && control('Show or hide key').textContent === 'H' &&
    control('Damage line').getAttribute('aria-checked') === 'false' && control('Show yourself').getAttribute('aria-checked') === 'true',
    'settings sent again are read back into every control');
  check(control('Damage line').closest('.hearth-setting-row').classList.contains('pcs-muted'), 'the damage line is dimmed while Damage is off');
  control('Show or hide key').click();
  await frames(2);
  const keys = Array.from(document.querySelectorAll('.wf-select-menu [role=option], .wf-select-menu button')).map(o => o.textContent.trim());
  check(keys.includes('Not set') && keys.includes('H') && !keys.includes('N'), 'the key list offers no key and leaves out DovahHub’s own');
  check(!keys.includes('J') && !keys.includes('K') && control('Show or hide key').closest('.hearth-setting-row').textContent.includes('Loadouts already uses that key.'),
    'loadout and cycle bindings are unavailable and an existing clash is explained');
  window.dovahhubCloseDropdown();
  await frames(2);

  // Move and size, with the keys
  sent.length = 0;
  const moveButton = Array.from(page.querySelectorAll('.pcs-button')).find(b => b.textContent === 'Move and size');
  moveButton.click();
  await frames(3);
  const layer = () => document.querySelector('.pce');
  const cardRect = () => layer().querySelector('.pc').getBoundingClientRect();
  const panelRow = name => Array.from(layer().querySelectorAll('.pce-rows dt')).find(dt => dt.textContent === name).nextElementSibling.textContent;
  check(layer() && document.documentElement.classList.contains('is-party-edit') && getComputedStyle(document.querySelector('.hearth-shell')).visibility === 'hidden',
    'Move and size puts the card over the game, DovahHub’s panels gone');
  check(layer().querySelectorAll('.pce-ghost').length === 6 && panelRow('Place') === 'Top left' && panelRow('Layout') === 'Horizontal',
    'the game’s HUD shows as outlines, and the panel says where the card is');
  key('Tab');
  check(panelRow('Place') === 'Under the compass', 'Tab snaps to the next preset');
  key('Tab', { shiftKey: true });
  check(panelRow('Place') === 'Top left', 'Shift+Tab goes back a preset');
  const before = cardRect();
  key('ArrowRight'); key('d', { shiftKey: true });
  check(Math.round(cardRect().left - before.left) === 48, 'arrows and WASD move it, Shift faster');
  key('e');
  check(panelRow('Scale') === '145%', 'E makes it larger');
  key('l');
  check(panelRow('Layout') === 'Vertical', 'L turns it between horizontal and vertical');
  key('Escape');
  check(!layer() && sent.length === 0 && closes.length === 0, 'Esc leaves it as it was, and does not close DovahHub');

  moveButton.click();
  await frames(3);
  key('Backspace');
  check(panelRow('Place') === 'Top left' && panelRow('Scale') === '100%' && panelRow('Layout') === 'Vertical', 'Backspace puts it back to its default');
  key('Tab'); key('Tab');
  key('Enter');
  check(!layer() && sent.length === 1 && sent[0].Anchor === 'topRight' && sent[0].Scale === '100' && sent[0].Layout === 'vertical',
    'Enter saves where it is, its scale and its layout');

  // ... and with the pad
  sent.length = 0;
  moveButton.click();
  await frames(3);
  await press('x');
  check(panelRow('Place') === 'Right middle', 'X snaps to the next preset');
  await press('rb');
  check(panelRow('Scale') === '105%', 'RB makes it larger');
  await press('y');
  check(panelRow('Layout') === 'Horizontal', 'Y turns its layout');
  await press('b');
  check(!layer() && sent.length === 0 && closes.length === 0, 'B leaves it as it was');
  moveButton.click();
  await frames(3);
  const at = cardRect();
  await press('left');
  check(Math.round(at.left - cardRect().left) === 4, 'the d-pad moves it one step');
  await press('start');
  check(panelRow('Place') === 'Top left' && panelRow('Scale') === '100%', 'Start puts it back to its default');
  await press('a');
  check(!layer() && sent.length === 1 && JSON.stringify(sent[0]) === '{"Anchor":"topLeft"}', 'A saves it, only what changed');

  const add = window.addEventListener, remove = window.removeEventListener;
  const resizes = new Set();
  try {
    window.addEventListener = function (type, fn, ...args) {
      if (type === 'resize') resizes.add(fn);
      return add.call(this, type, fn, ...args);
    };
    window.removeEventListener = function (type, fn, ...args) {
      if (type === 'resize') resizes.delete(fn);
      return remove.call(this, type, fn, ...args);
    };
    for (let i = 0; i < 20; i++) {
      moveButton.click();
      if (!layer() || !resizes.size) throw Error('editor did not start');
      key(i % 2 ? 'Enter' : 'Escape');
      if (layer() || resizes.size) throw Error('a resize listener survived visit ' + i);
    }
    check(true, 'twenty visits release the editor and renderer resize listeners');
  } finally {
    window.addEventListener = add;
    window.removeEventListener = remove;
  }

  // opened by the card's key: Move and size at once, and DovahHub closes after it
  document.querySelector('.hearth-route-tab[data-route="inventory"]').click();
  await wait(100);
  window.dovahhubOpening('party-card');
  await frames(3);
  check(!!layer(), 'the card’s key, held, opens Move and size');
  key('Escape');
  check(!layer() && closes.length === 1 && closes[0] === 'party-card' && page.hidden, 'leaving it closes DovahHub again');

  window.setTimeout = realSetTimeout;
  return checks;
};
