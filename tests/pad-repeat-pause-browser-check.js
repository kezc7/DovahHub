// node tests/module-host-browser-check.js --check tests/pad-repeat-pause-browser-check.js
// DHUB-271: a D-pad direction held as DovahHub closes stops repeating then: the page's controller is paused, and its
// repeat timer no longer moves the selection behind the closed menu. The closed menu's view is hidden, so no frame
// comes to stop it later: frames are run by hand here, and none runs from the pause on. Simulated pad only.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const pad = { connected: true, buttons: Array.from({ length: 17 }, () => ({ pressed: false, value: 0 })), axes: [0, 0, 0, 0] };
  const original = Object.getOwnPropertyDescriptor(navigator, 'getGamepads');
  Object.defineProperty(navigator, 'getGamepads', { configurable: true, value: () => [pad] });
  const realFrame = window.requestAnimationFrame;
  let queued = [];
  window.requestAnimationFrame = cb => { queued.push(cb); return queued.length; };
  const frame = () => { const now = performance.now(), run = queued; queued = []; run.forEach(cb => cb(now)); };
  const frames = async (ms) => { const end = performance.now() + ms; do { frame(); await wait(16); } while (performance.now() < end); };
  const seen = [];
  const off = window.MeridianInput.onAction(e => { if (e.control === 'dpadDown') seen.push(e.phase); });
  try {
    window.dovahhubInputPaused(false);
    await frames(350);  // past the controller's 300 ms settle after resuming
    pad.buttons[13] = { pressed: true, value: 1 };  // D-pad down, held
    await frames(50);
    check(seen.includes('press'), 'the held direction is pressed: ' + seen.join());
    await frames(600);
    check(seen.includes('repeat'), 'and repeats while held');
    queued = [];  // the view is hidden: the frame already asked for never runs, nor any after it
    window.dovahhubInputPaused(true);  // DovahHub closes with the direction still held
    const before = seen.filter(p => p === 'repeat').length;
    await wait(500);
    check(seen.filter(p => p === 'repeat').length === before, 'no repeat after the pause: ' + seen.join());
  } finally {
    window.requestAnimationFrame = realFrame;
    if (typeof off === 'function') off();
    pad.buttons[13] = { pressed: false, value: 0 };
    if (original) Object.defineProperty(navigator, 'getGamepads', original); else delete navigator.getGamepads;
  }
  return checks;
};
