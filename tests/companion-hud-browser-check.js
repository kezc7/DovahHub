// node tests/module-host-browser-check.js --check tests/companion-hud-browser-check.js
module.exports = async function () {
  const checks = [];
  const check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const settingsRow = document.getElementById('setting-companion-hud-row');
  window.dovahhubSetSettings({ companionHudAvailable: true, companionHud: true });
  check(settingsRow.hidden, 'a browser without the native setting listener cannot change the HUD');
  window.dovahhubSetCompanionHud = () => {};
  window.dovahhubSetSettings({ companionHudAvailable: false, companionHud: true });
  check(settingsRow.hidden, 'PrismaUI does not offer the Companion HUD');

  const frame = document.createElement('iframe');
  frame.style.cssText = 'display:block; width:800px; height:600px';
  const loaded = new Promise(resolve => { frame.onload = resolve; });
  frame.src = '/companion-hud.html';
  document.body.appendChild(frame);
  await loaded;

  try {
    const win = frame.contentWindow;
    const doc = frame.contentDocument;
    const list = doc.getElementById('companions');
    check(list.children.length === 0, 'the passive page starts empty');
    check(win.getComputedStyle(doc.body).pointerEvents === 'none' && !doc.querySelector('button,a,input,[tabindex]'),
      'the HUD has no interactive controls');

    const lydia = { id: 1, name: 'Lydia', portrait: '', health: 77, magicka: 0, stamina: 45 };
    const jzargo = { id: 2, name: "J’zargo", portrait: 'portraits/jzargo.png', health: 95, magicka: 22, stamina: 80 };
    let requested;
    win.dovahhubHudImage = raw => { requested = JSON.parse(raw).path; };
    win.dovahhubHudUpdate([lydia, jzargo]);
    const first = list.children[0];
    const second = list.children[1];
    check(first.querySelector('.name').textContent === 'Lydia' && first.querySelector('.portrait span').textContent === 'L' &&
      first.querySelector('img').hidden, 'a follower without a saved portrait has an initial');
    check(Array.from(first.querySelectorAll('.vital span')).map(bar => bar.style.width).join(',') === '77%,0%,45%',
      'health, magicka and stamina have independent fills');
    const portrait = second.querySelector('img');
    check(portrait.getAttribute('src').startsWith(jzargo.portrait + '?hud='), 'the saved portrait is loaded by relative URL');
    portrait.dispatchEvent(new Event('error'));
    check(requested === jzargo.portrait, 'a missing page image uses the native picture reader');
    const fallback = 'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+jJioAAAAASUVORK5CYII=';
    win.dovahhubImageData({ path: requested, dataUrl: fallback });
    portrait.dispatchEvent(new Event('load'));
    check(!portrait.hidden && portrait.getAttribute('src') === fallback, 'the reply displays the cached portrait');

    win.dovahhubHudUpdate([{ ...lydia, health: 16 }, jzargo]);
    check(list.children[0] === first && list.children[1] === second &&
      first.querySelector('.health span').style.width === '16%' && portrait.getAttribute('src') === fallback,
      'a new snapshot updates the bars in place without reloading portraits or moving rows');
    win.dovahhubHudUpdate([jzargo]);
    check(list.children.length === 1 && list.children[0] === second, 'a follower leaving the party removes only that row');
    win.dovahhubHudUpdate([]);
    check(list.children.length === 0, 'an empty snapshot clears the overlay');
  } finally {
    frame.remove();
  }
  return checks;
};
