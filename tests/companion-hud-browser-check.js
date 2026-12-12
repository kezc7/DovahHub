// node tests/module-host-browser-check.js --check tests/companion-hud-browser-check.js
// DHUB-201 / DHUB-221: the party card's HUD page (companion-hud.html, drawn by companion-hud.js). Native's patches go in
// and rows come out in the order and fold native chose; rows update in place; portraits fall back to native's reader;
// summons sit under their owner; "+N more" and the away line; the card keeps to its anchor; and whatever the settings
// it never takes more than 45% of the screen's height or 60% of its width. DHUB-201's whole-list call still works.
module.exports = async function () {
  const checks = [];
  const check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const settingsRow = document.getElementById('setting-companion-hud-row');
  window.dovahhubSetSettings({ companionHudAvailable: true, companionHud: true });
  check(settingsRow.hidden, 'a browser without the native setting listener cannot change the party card');
  window.dovahhubSetCompanionHud = () => {};
  window.dovahhubSetSettings({ companionHudAvailable: false, companionHud: true });
  check(settingsRow.hidden, 'PrismaUI does not offer the party card');
  window.dovahhubSetSettings({ companionHudAvailable: true, companionHud: true });
  check(!settingsRow.hidden && !document.querySelector('.pcs-setup').hidden, 'Magelight offers the party card, with its Set up button');

  const frame = document.createElement('iframe');
  frame.style.cssText = 'display:block; width:800px; height:600px; position:fixed; left:0; top:0; border:0';
  const loaded = new Promise(resolve => { frame.onload = resolve; });
  frame.src = '/companion-hud.html';
  document.body.appendChild(frame);
  await loaded;
  const frames = n => new Promise(resolve => { let count = 0; (function tick() { if (++count > n) resolve(); else frame.contentWindow.requestAnimationFrame(tick); })(); });

  try {
    const win = frame.contentWindow;
    const doc = frame.contentDocument;
    const card = doc.querySelector('.pc');
    const list = doc.querySelector('.pc-list');
    check(card && card.hidden && list.children.length === 0, 'the page starts empty and hidden');
    check(win.getComputedStyle(doc.body).pointerEvents === 'none' && !doc.querySelector('button,a,input,[tabindex]'),
      'the card has no interactive controls');

    const drawn = [];
    win.dovahhubHudDrawn = raw => drawn.push(JSON.parse(raw));
    let requested;
    win.dovahhubHudImage = raw => { requested = JSON.parse(raw).path; };
    const look = { anchor: 'topLeft', x: 0.025, y: 0.12, scale: 100, horizontal: false, opacity: 90, mostRows: 8, portraits: true, level: true,
      combatState: true, lowWarning: true, direction: true, damageLine: true, language: 'en' };
    win.dovahhubHudSettings(look);
    const lydia = { id: 1, kind: 'member', name: 'Lydia', level: 24, health: 77, magicka: 0, stamina: 45, state: 'active' };
    const jzargo = { id: 2, kind: 'member', name: 'J’zargo', level: 31, health: 95, magicka: 22, stamina: 80, state: 'active', face: 'portraits/jzargo.png', faceVersion: 3 };
    const atronach = { id: 9, kind: 'summon', owner: 2, name: 'Flame Atronach', health: 60, magicka: 0, stamina: 0, state: 'active', seconds: 41 };
    win.dovahhubHudPatch({ reset: true, rows: [lydia, jzargo, atronach], frame: { order: [2, 1], count: 2, size: 'full' } });
    await frames(2);
    const rows = () => Array.from(list.children);
    check(!card.hidden && rows().length === 2, 'two members make two rows');
    check(rows()[0].querySelector('.pc-name').textContent === 'J’zargo' && rows()[1].querySelector('.pc-name').textContent === 'Lydia',
      'the rows follow the order native sends');
    check(doc.querySelector('.pc-count').textContent === '2', 'the head counts the party');
    const lydiaRow = rows()[1];
    check(lydiaRow.querySelector('.pc-face span').textContent === 'L' && lydiaRow.querySelector('.pc-face img').hidden,
      'a member without a portrait has an initial');
    check(['h', 'mg', 'st'].map(c => lydiaRow.querySelector('.pc-bar.' + c + ' i').style.width).join(',') === '77%,0%,45%',
      'health, magicka and stamina have their own fills');
    check(lydiaRow.querySelector('.pc-lv').textContent === 'Lv 24', 'the level shows');
    const sub = rows()[0].querySelector('.pc-subs .pc-sub');
    check(sub && sub.querySelector('span').textContent === 'Flame Atronach' && sub.querySelector('em').textContent === '41s',
      'a summon sits under whoever raised it, with its seconds left');

    const portrait = rows()[0].querySelector('.pc-face img');
    check(portrait.getAttribute('src') === 'portraits/jzargo.png?v=3', 'the portrait is loaded by relative URL with its version');
    portrait.dispatchEvent(new Event('error'));
    check(requested === 'portraits/jzargo.png', 'a portrait the page cannot read is asked of native');
    const fallback = 'data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+jJioAAAAASUVORK5CYII=';
    win.dovahhubImageData({ path: requested, dataUrl: fallback });
    portrait.dispatchEvent(new Event('load'));
    check(!portrait.hidden && portrait.getAttribute('src') === fallback, 'native’s reply shows the portrait');

    const first = rows()[0];
    win.dovahhubHudPatch({ rows: [{ ...lydia, health: 16, low: true, combat: true }], frame: { order: [2, 1], count: 2, size: 'full', fight: true } });
    await frames(2);
    check(rows()[0] === first && rows()[1] === lydiaRow && lydiaRow.querySelector('.pc-bar.h i').style.width === '16%' &&
      portrait.getAttribute('src') === fallback, 'a patch updates the bars in place, without moving rows or reloading portraits');
    check(lydiaRow.classList.contains('is-low') && lydiaRow.classList.contains('is-combat') && !doc.querySelector('.pc-fight').hidden,
      'low health and the fight show');
    win.dovahhubHudSettings({ ...look, lowWarning: false, combatState: false });
    check(!lydiaRow.classList.contains('is-low') && !lydiaRow.classList.contains('is-combat') && doc.querySelector('.pc-fight').hidden,
      'the low-health warning and combat state each have their switch');
    win.dovahhubHudSettings(look);

    win.dovahhubHudPatch({ rows: [{ ...lydia, state: 'down', health: 0 }], frame: { order: [2, 1], count: 2, size: 'full' } });
    check(lydiaRow.classList.contains('is-down') && lydiaRow.querySelector('.pc-chip').textContent === 'Downed', 'a member bleeding out shows Downed');
    // the player's answer (11 Dec): a follower who dies stays on the card, greyed, until the player changes cell (native drops them then)
    win.dovahhubHudPatch({ rows: [{ ...lydia, state: 'fallen', health: 0 }], frame: { order: [2, 1], count: 2, size: 'full' } });
    check(rows()[1] === lydiaRow && lydiaRow.classList.contains('is-fallen') && win.getComputedStyle(lydiaRow).filter.includes('grayscale') &&
      lydiaRow.querySelector('.pc-chip').textContent === 'Fallen', 'a fallen member stays on the card, greyed, marked Fallen');
    win.dovahhubHudPatch({ removed: [9], rows: [], frame: { order: [2, 1], count: 2, size: 'full' } });
    check(!doc.querySelector('.pc-sub'), 'a summon that goes is removed');

    // "+N more" and the away line
    win.dovahhubHudPatch({ frame: { order: [2, 1], count: 4, size: 'full', more: [{ id: 5, name: 'Serana', health: 20, danger: true }],
      away: [{ id: 6, name: 'Vilkas', activity: 'waiting' }] } });
    check(doc.querySelector('.pc-more .pc-label').textContent === '+1 more' && doc.querySelector('.pc-pip.b0.is-danger') &&
      doc.querySelector('.pc-more .pc-names').textContent === 'Serana', 'the folded members show as “+N more”, a pip each');
    check(doc.querySelector('.pc-away .pc-names').textContent === 'Vilkas (Waiting)', 'away members show on one line');

    // where it sits: top right is right of the middle, inside the screen's margin
    win.dovahhubHudSettings({ ...look, anchor: 'topRight' });
    let r = card.getBoundingClientRect();
    check(Math.abs(r.right - (800 - 0.025 * 800)) <= 1 && Math.abs(r.top - 0.12 * 600) <= 1, 'the card sits at its anchor and offset');
    check(drawn.length > 0 && drawn[drawn.length - 1].width === 800 && drawn[drawn.length - 1].height === 600 &&
      drawn[drawn.length - 1].size === 'full', 'the page tells native the size it drew and the screen it is on');

    // the hard limit: twelve members asked for at Full and 160% in 800 x 600
    const many = [];
    for (let i = 0; i < 12; i++) many.push({ id: 100 + i, kind: 'member', name: 'Member ' + i, level: 10 + i, health: 90, magicka: 50, stamina: 50, state: 'active' });
    win.dovahhubHudSettings({ ...look, scale: 160, mostRows: 12 });
    win.dovahhubHudPatch({ reset: true, rows: many, frame: { order: many.map(m => m.id), count: 12, size: 'full' } });
    await frames(2);
    r = card.getBoundingClientRect();
    check(r.height <= 600 * 0.45 + 1 && r.width <= 800 * 0.6 + 1, 'the card never takes more than 45% of the height or 60% of the width (' +
      Math.round(r.width) + ' x ' + Math.round(r.height) + ')');
    check(card.classList.contains('pc--minimal') && !doc.querySelector('.pc-more').hidden, 'past the limit it steps down a size, then folds harder');
    win.dovahhubHudSettings({ ...look, scale: 100, mostRows: 12, horizontal: true });
    r = card.getBoundingClientRect();
    check(card.classList.contains('pc--h') && r.width <= 800 * 0.6 + 1, 'horizontal tiles keep to the limit too');

    for (const horizontal of [false, true]) {
      win.dovahhubHudSettings({ ...look, scale: 160, horizontal, mostRows: 12 });
      for (const down of [false, true]) {
        const hurt = many.map(m => ({ ...m, health: down ? 0 : 5, low: !down, state: down ? 'down' : 'active' }));
        if (down) hurt.unshift({ ...hurt[0], id: 42, kind: 'player', name: 'Player' });
        win.dovahhubHudPatch({ reset: true, rows: hurt, frame: { order: hurt.map(m => m.id), count: 12, size: 'full' } });
        r = card.getBoundingClientRect();
        check(r.height <= 271 && r.width <= 481 && r.left >= 0 && r.top >= 0 && r.right <= 800 && r.bottom <= 600,
          'twelve hurt companions fit at 160%, horizontal=' + horizontal + ', down=' + down + ' (' + r.width + ' x ' + r.height + ')');
        if (horizontal) check(rows().length >= 2, 'long folded names leave space for multiple tiles');
        check(rows().length + card.querySelectorAll('.pc-pip.is-danger').length === hurt.length, 'every hidden danger row has a warning pip');
        if (down) check(rows()[0].querySelector('.pc-name').textContent === 'Player', 'the player stays visible');
      }
    }
    for (const kind of ['summon', 'mount']) {
      win.dovahhubHudPatch({ reset: true, rows: [{ id: 8, owner: 42, name: kind, kind, health: 50 }], frame: { order: [], size: 'minimal' } });
      check(!card.hidden && card.querySelector('.pc-subs-alone .pc-sub').offsetHeight > 0, kind + ' alone is visible without a player row');
      win.dovahhubHudPatch({ removed: [8] });
      check(card.hidden, 'removing the last ' + kind + ' hides the card');
    }

    // DHUB-201's whole-list call
    win.dovahhubHudSettings(look);
    win.dovahhubHudUpdate([{ id: 1, name: 'Lydia', portrait: '', health: 50, magicka: 10, stamina: 20 }]);
    check(rows().length === 1 && rows()[0].querySelector('.pc-name').textContent === 'Lydia', 'the whole-list call still draws');
    win.dovahhubHudUpdate([]);
    check(card.hidden, 'an empty list hides the card');
    win.dovahhubHudPatch({ reset: true });
    check(card.hidden && rows().length === 0, 'a reset clears the card');
  } finally {
    frame.remove();
  }
  return checks;
};
