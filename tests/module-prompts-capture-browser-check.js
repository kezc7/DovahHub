// DHUB-236 and DHUB-237: a module tab's own prompt bar, and capture mode. Headless Edge, simulated native and a simulated
// pad (navigator.getGamepads), never Skyrim proof.
//   node tests/module-host-browser-check.js --check tests/module-prompts-capture-browser-check.js
module.exports = async function () {
  const checks = [];
  const check = (ok, name) => { if (!ok) throw new Error('FAILED: ' + name); checks.push(name); };
  const wait = (ms) => new Promise((r) => setTimeout(r, ms));
  const until = async (fn, ms) => { for (let t = 0; t < (ms || 3000); t += 25) { if (fn()) return true; await wait(25); } return false; };
  const manifest = await (await fetch('/modules/sample/module.json')).json();
  const closes = [];
  window.dovahhubClose = function (reason) { closes.push(reason); };
  window.dovahhubSetModules(['sample'], [{ id: 'sample', tab: manifest.tab, pageDir: 'modules/sample/', version: manifest.version, registered: true, pageOnly: true, settings: null }]);
  const tab = document.querySelector('.hearth-route-tab[data-route="module-sample"]');
  tab.click();
  const panel = document.querySelector('[data-route-panel="module-sample"]');
  check(await until(() => panel.querySelector('#sample-ping')), 'the sample module page is in');
  const mod = window.dovahhubModule('sample');
  check(typeof mod.setPrompts === 'function' && typeof mod.capture === 'function', 'a module has setPrompts and capture');
  const bar = document.querySelector('.hearth-footer-prompts');
  const shown = () => Array.from(bar.querySelectorAll('.hearth-controller-prompt')).map((p) => p.querySelector('.hearth-controller-prompt__glyph').textContent + ' ' + p.textContent.slice(p.querySelector('.hearth-controller-prompt__glyph').textContent.length));

  // ---- DHUB-236, keyboard form ----
  const ran = [];
  mod.setPrompts([
    { pad: 'south', key: 'Enter', text: 'Choose' },
    { pad: 'west', key: 'E', text: 'Edit', run: () => ran.push('edit') },
    { pad: ['leftTrigger', 'rightTrigger'], key: null, text: 'Page', run: () => ran.push('page') },
    { pad: 'east', key: 'Esc', keys: ['Escape'], text: 'Cancel', run: () => ran.push('cancel') },
    { pad: 'leftShoulder', key: null, text: 'Not mine', run: () => ran.push('lb') }
  ]);
  check(shown().join('|') === 'Enter Choose|E Edit|Esc Cancel', 'the keyboard form shows the module\'s keys, and Esc Cancel stands for Close');
  bar.querySelectorAll('.hearth-controller-prompt')[1].click();
  check(ran.pop() === 'edit', 'a prompt with an action is clickable');
  check(bar.querySelectorAll('.hearth-controller-prompt')[0].tagName === 'SPAN', 'a prompt without one is not');
  document.body.dispatchEvent(new KeyboardEvent('keydown', { key: 'e', code: 'KeyE', bubbles: true }));
  check(ran.pop() === 'edit', 'its one-letter key runs it from the keyboard');
  document.body.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', code: 'Escape', bubbles: true }));
  check(ran.pop() === 'cancel' && !closes.length, 'Escape runs the module\'s Cancel and does not close DovahHub');
  mod.setPrompts([{ pad: 'south', key: 'Enter', text: 'Choose' }]);
  check(shown().join('|') === 'Enter Choose|ESC Close', 'with no Esc of its own, DovahHub adds ESC Close');
  document.body.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', code: 'Escape', bubbles: true }));
  check(closes.pop() === 'escape', 'and Escape closes DovahHub as before');

  // ---- the pad ----
  const buttons = Array.from({ length: 17 }, () => ({ pressed: false, value: 0 }));
  const pad = { connected: true, buttons: buttons, axes: [0, 0, 0, 0], id: 'test pad', index: 0, mapping: 'standard' };
  navigator.getGamepads = function () { return [pad]; };
  const set = (index, on) => { buttons[index] = { pressed: on, value: on ? 1 : 0 }; };
  const tap = async (index, ms) => { set(index, true); await wait(ms || 90); set(index, false); await wait(90); };
  const A = 0, B = 1, X = 2, LB = 4, RB = 5, LT = 6, DOWN = 13;
  window.dovahhubOpening('');
  await wait(600);  // DovahHub takes what's held for a moment after opening as held, not pressed
  await tap(DOWN);  // wakes the pad: Meridian takes the first reading as it is
  check(await until(() => document.documentElement.dataset.meridianInput === 'gamepad' || (window.MeridianInput.getState().device === 'gamepad')), 'the simulated pad is in use');
  mod.setPrompts([
    { pad: 'south', key: 'Enter', text: 'Choose' },
    { pad: 'west', key: 'E', text: 'Edit', run: () => ran.push('edit') },
    { pad: ['leftTrigger', 'rightTrigger'], key: null, text: 'Page', run: () => ran.push('page') },
    { pad: 'east', key: 'Esc', keys: ['Escape'], text: 'Cancel', run: () => ran.push('cancel') }
  ]);
  check(await until(() => shown()[0] === 'A Choose'), 'the pad form shows the module\'s buttons');
  check(shown().join('|') === 'A Choose|X Edit|LT / RT Page|B Cancel|LB / RB Switch tab', 'two controls read "LT / RT", and DovahHub adds LB / RB Switch tab');
  await tap(X);
  check(ran.pop() === 'edit', 'X runs the module\'s Edit');
  await tap(LT);
  check(ran.pop() === 'page', 'LT runs Page');
  await tap(B);
  check(ran.pop() === 'cancel' && !closes.length, 'B runs the module\'s Cancel instead of closing DovahHub');
  mod.setPrompts([{ pad: 'leftShoulder', key: null, text: 'Mine?', run: () => ran.push('lb') }]);
  await tap(RB);
  check(!ran.length && !tab.classList.contains('is-active'), 'RB stays DovahHub\'s tab switch');
  tab.click();
  await wait(100);
  check(shown().join('|').includes('Mine?') && shown().slice(-1)[0] === 'B Close', 'a module that names a bumper gets no Switch tab added, and B Close is added');
  mod.setPrompts(null);
  check(shown().join('|') === 'LB + A Open DovahHub|B Close|LB / RB Switch tab', 'setPrompts(null) gives the bar back to DovahHub');
  await tap(B);
  check(closes.pop() === 'controller', 'and B closes DovahHub again');

  // ---- DHUB-237: capture mode ----
  const got = [];
  let ended = '';
  const ping = panel.querySelector('#sample-ping');
  ping.focus();
  ping.dispatchEvent(new FocusEvent('focusin', { bubbles: true }));
  let clicks = 0;
  ping.addEventListener('click', () => { clicks += 1; });
  let cap = mod.capture({ onButton: (e) => got.push(e.control + ':' + e.phase), onKey: (e) => got.push('key ' + e.code + ' ' + e.dik + ' ' + e.phase), onEnd: (r) => { ended = r; } });
  check(document.documentElement.classList.contains('is-module-capture') && cap.active, 'a capture is on');
  check(shown().join('|') === 'B Hold to stop', 'its prompt says hold B to stop');
  set(LB, true); await wait(90); await tap(A); set(LB, false); await wait(90);
  check(got.join(',') === 'leftShoulder:press,south:press,south:release,leftShoulder:release', 'LB, A reach the module in order, with releases: ' + got.join(','));
  check(clicks === 0 && tab.classList.contains('is-active'), 'A clicked nothing and LB switched no tab');
  got.length = 0;
  await tap(DOWN);
  check(got.join(',') === 'dpadDown:press,dpadDown:release', 'the D-pad reaches the module and moves nothing');
  got.length = 0;
  await tap(B, 150);
  check(got.join(',') === 'east:press,east:release' && !ended && !closes.length, 'a tap of B is a button to capture, not a close');
  document.body.dispatchEvent(new KeyboardEvent('keydown', { key: 'k', code: 'KeyK', bubbles: true }));
  check(got.pop() === 'key KeyK 37 press', 'a key reaches the module with its scan code');
  set(B, true);
  await wait(2300);
  check(ended === 'held' && !cap.active && !document.documentElement.classList.contains('is-module-capture'), 'holding B for two seconds ends it');
  set(B, false); await wait(120);
  check(!closes.length, 'and the B release afterwards does not close DovahHub');
  check(shown().join('|') === 'LB + A Open DovahHub|B Close|LB / RB Switch tab', 'the bar is DovahHub\'s again');
  await tap(A);
  check(clicks === 1, 'after the capture, A clicks the highlight again');
  cap = mod.capture({ onEnd: (r) => { ended = r; } });
  cap.end();
  check(ended === 'done', 'end() finishes it as done');
  cap = mod.capture({ onEnd: (r) => { ended = r; } });
  document.body.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', code: 'Escape', bubbles: true }));
  check(ended === 'escape' && !closes.length, 'Escape stops it and does not close DovahHub');
  cap = mod.capture({ onEnd: (r) => { ended = r; } });
  const second = mod.capture({ onEnd: () => {} });
  check(ended === 'closed' && second.active, 'a second capture ends the first');
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  check(!second.active, 'changing tab ends it');
  tab.click();
  // DHUB-250: a capture's onEnd starts another while a third replaces it: none is left listening.
  let bKeys = 0, bEnded = '';
  const a = mod.capture({ onEnd: () => { mod.capture({ onKey: () => { bKeys += 1; }, onEnd: (r) => { bEnded = r; } }); } });
  const c = mod.capture({ onEnd: () => {} });
  check(bEnded === 'closed' && !a.active && c.active, 'a capture started as the one before ended is ended too: ' + bEnded);
  c.end();
  check(!window.dovahhubModuleCaptureActive(), 'then no capture is on');
  document.body.dispatchEvent(new KeyboardEvent('keydown', { key: 'k', code: 'KeyK', bubbles: true }));
  check(bKeys === 0, 'and none still takes keys');
  cap = mod.capture({ onEnd: (r) => { ended = r; }, prompts: [{ pad: 'east', key: 'Esc', text: 'Hold B: stop' }] });
  check(shown().join('|') === 'B Hold B: stop', 'a capture can name its own prompts');
  window.dovahhubClosed();
  check(!cap.active && ended === 'closed', 'closing DovahHub ends it');
  navigator.getGamepads = function () { return []; };
  return checks;
};
