// setup: player-outfit-browser-setup.js; tab wardrobe
// DHUB-230: before and after in the Wardrobe (Option A, side by side), the page's half. Once DovahHub offers the before
// of the person trying an outfit on, "Side by side" (kept in DovahHub.ini between visits) puts the Before picture beside
// the outfit and asks for it with its box; "Outfit only" keeps one picture; one drag turns both. An offer for anyone
// else, or none, leaves the panel as it was; leaving the tab lets the before go. Your outfits gets the same. Simulated
// native only.
async page => {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const gif = 'data:image/gif;base64,R0lGODlhAQABAAAAACw=';
  await page.evaluate(() => {
    window.beforeAsks = []; window.beforeViews = []; window.cameraSends = [];
    window.dovahhubSetPersonBefore = raw => beforeAsks.push(JSON.parse(raw));
    window.dovahhubSetWardrobeBeforeAfter = raw => beforeViews.push(JSON.parse(raw).view);
    window.dovahhubSetPeopleCamera = raw => cameraSends.push(JSON.parse(raw));
  });
  await page.locator('#wardrobe-try-who').selectOption('Test.esp:123');
  await page.locator('#wardrobe-new').click();
  await page.locator('#wardrobe-preview').click();
  check(await page.evaluate(() => playerOutfitCalls.npc.some(c => c.refId === 123 && Array.isArray(c.items))), 'Try on dresses the companion');
  const state = () => page.evaluate(() => ({
    pair: document.getElementById('wardrobe-try-pair').classList.contains('is-pair'),
    before: !document.getElementById('wardrobe-before-frame').hidden,
    chips: !document.getElementById('wardrobe-before-chips').hidden,
    image: !document.getElementById('wardrobe-before-image').hidden,
    last: beforeAsks.at(-1) || null
  }));
  let now = await state();
  check(!now.pair && !now.before && !now.chips, 'one picture until DovahHub offers a before');
  check(!beforeAsksHas(now, 123), 'nothing asked before the offer');
  function beforeAsksHas(s, refId) { return !!s.last && s.last.refId === refId; }
  await page.evaluate(() => window.dovahhubPersonBeforeImage({ refId: 124, gpu: true, url: null }));
  now = await state();
  check(!now.pair && !now.chips, 'an offer for someone else is not their before');
  await page.evaluate(() => window.dovahhubPersonBeforeImage({ refId: 123, gpu: true, url: null }));
  now = await state();
  check(now.pair && now.before && now.chips && !now.image, 'offered: side by side, the Before half waiting for its picture');
  check(now.last && now.last.refId === 123 && now.last.visible && now.last.width > 4 && now.last.height > 4, 'the Before box is asked for, on screen');
  const halves = await page.evaluate(() => [document.getElementById('wardrobe-before-frame'), document.getElementById('wardrobe-try-frame')]
    .map(el => el.getBoundingClientRect()).map(r => ({ x: r.x, w: r.width, h: r.height })));
  check(halves[0].x < halves[1].x && Math.abs(halves[0].w - halves[1].w) < 2 && Math.abs(halves[0].h - halves[1].h) < 2, 'Before on the left, the outfit on the right, the same size');
  check(Math.abs(now.last.width - Math.round(halves[0].w)) <= 1, 'the box asked for is the Before half');
  check(await page.locator('#wardrobe-before-frame .wf-wardrobe-tag').textContent() === 'Before', 'the Before picture is labelled');
  await page.evaluate(url => window.dovahhubPersonBeforeImage({ refId: 123, gpu: true, url }), gif);
  now = await state();
  check(now.image, 'the drawn before shows in its half');
  // The pad: the chips are stops of their own, reached from the buttons below, and A picks one (as in the mockup).
  const pad = await page.evaluate(async () => {
    const frames = n => new Promise(resolve => { let c = 0; (function tick() { if (++c > n) resolve(); else requestAnimationFrame(tick); })(); });
    const feed = mask => window.__dovahhubPad(mask, 0, 0, 0, 0, 0, 0);
    const press = async mask => { feed(mask); await frames(2); feed(0); await frames(3); };
    const marked = () => { const el = document.querySelector('[data-meridian-focused]'); return el ? el.id : ''; };
    window.dovahhubSetSettings({ language: 'en', controllerAvailable: true, controllerEnabled: true, openModifier: 'leftShoulder', openButton: 'south', theme: 'skyrim', wardrobeBeforeAfter: 'side' });
    feed(0); await frames(6);
    const start = document.getElementById('wardrobe-preview');
    start.focus({ preventScroll: true }); start.dispatchEvent(new FocusEvent('focusin', { bubbles: true }));
    const seen = [];
    for (let i = 0; i < 4 && !/^wardrobe-before-(side|outfit)$/.test(marked()); i++) { await press(0x0001); seen.push(marked()); }
    const reached = marked();
    await press(0x0008);
    const right = marked();
    await press(0x1000);
    const picked = document.getElementById('wardrobe-before-outfit').getAttribute('aria-pressed') === 'true';
    await press(0x0004);
    await press(0x1000);
    return { reached, right, picked, back: document.getElementById('wardrobe-before-side').getAttribute('aria-pressed') === 'true', seen };
  });
  check(/^wardrobe-before-(side|outfit)$/.test(pad.reached), 'Up from Try on reaches the chips (' + pad.seen.join(' > ') + ')');
  check(pad.right === 'wardrobe-before-outfit', 'Right moves from Side by side to Outfit only');
  check(pad.picked && pad.back, 'A picks either chip');
  check((await state()).pair, 'and Side by side is back for the rest');
  // Every language: the chips and the Before label say their words, and fit.
  const fits = await page.evaluate(async () => {
    const out = [];
    for (const code of ['fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko', 'en']) {
      await DovahHubI18n.setLanguage(code, false);
      await new Promise(done => requestAnimationFrame(done));
      const els = ['wardrobe-before-side', 'wardrobe-before-outfit'].map(id => document.getElementById(id)).concat([document.querySelector('#wardrobe-before-frame .wf-wardrobe-tag')]);
      const english = { 'wardrobe-before-side': 'Side by side', 'wardrobe-before-outfit': 'Outfit only' };
      els.forEach(el => {
        const text = el.textContent.trim();
        if (!text || el.scrollWidth > el.clientWidth + 1 || (code !== 'en' && english[el.id] === text)) out.push(code + ' ' + (el.id || 'tag') + ' "' + text + '"');
      });
    }
    return out;
  });
  check(fits.length === 0, 'the chips and the label are translated and fit in all ten languages' + (fits.length ? ': ' + fits.join(', ') : ''));
  // One camera: a drag on the Before half turns the person, as on the outfit.
  const sent = await page.evaluate(() => cameraSends.length);
  await page.evaluate(async () => {
    const frame = document.getElementById('wardrobe-before-frame'), r = frame.getBoundingClientRect();
    const at = (type, dx) => frame.dispatchEvent(new PointerEvent(type, { bubbles: true, pointerId: 1, clientX: r.x + r.width / 2 + dx, clientY: r.y + r.height / 2 }));
    at('pointerdown', 0);
    for (const dx of [15, 30, 45, 60]) { at('pointermove', dx); await new Promise(done => requestAnimationFrame(done)); }
    at('pointerup', 60);
    await new Promise(done => setTimeout(done, 150));
  });
  check(await page.evaluate(n => cameraSends.length > n, sent), 'dragging the Before picture turns both');
  // Outfit only: one picture, remembered.
  await page.locator('#wardrobe-before-outfit').click();
  now = await state();
  check(!now.pair && !now.before && now.chips, 'Outfit only: one picture, the chips stay');
  check(await page.evaluate(() => beforeViews.at(-1)) === 'outfit', 'the choice is saved');
  check(now.last.refId === 123 && !now.last.visible, 'its box is put away, the before kept');
  check(await page.locator('#wardrobe-before-outfit').getAttribute('aria-pressed') === 'true', 'the chip says which is on');
  await page.locator('#wardrobe-before-side').click();
  check((await state()).pair && await page.evaluate(() => beforeViews.at(-1)) === 'side', 'Side by side again');
  // The setting from DovahHub.ini, as on the next visit.
  await page.evaluate(() => window.dovahhubSetSettings({ theme: 'skyrim', language: 'en', wardrobeBeforeAfter: 'outfit' }));
  check(!(await state()).pair, 'the kept choice comes back with the settings');
  await page.evaluate(() => window.dovahhubSetSettings({ theme: 'skyrim', language: 'en', wardrobeBeforeAfter: 'side' }));
  // Withdrawn (the outfit came off): one picture, no chips.
  await page.evaluate(() => window.dovahhubPersonBeforeImage({ refId: 123, gpu: false, url: null }));
  now = await state();
  check(!now.pair && !now.chips, 'no before: the panel keeps its one picture');
  // Your outfits: the player's before after Equip, the same layout.
  await page.locator('#wardrobe-mode-player').click();
  await page.evaluate(() => new Promise(done => setTimeout(done, 100)));
  check(await page.evaluate(() => beforeAsks.some(a => a.refId === 0)), 'leaving the companion lets their before go');
  await page.evaluate(() => window.dovahhubPersonBeforeImage({ refId: 20, gpu: true, url: null }));
  now = await state();
  check(now.pair && now.chips && now.last.refId === 20 && now.last.visible, 'Your outfits: the player\'s before shows side by side');
  // Leaving the tab: their before goes.
  const asked = await page.evaluate(() => beforeAsks.length);
  await page.evaluate(() => document.querySelector('.hearth-route-tab[data-route="inventory"]').click());
  await page.evaluate(() => new Promise(done => setTimeout(done, 100)));
  check(await page.evaluate(n => beforeAsks.slice(n).some(a => a.refId === 0), asked), 'leaving the tab lets the before go');
  return checks;
}
