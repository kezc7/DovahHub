// Simulated bridge: tests the carrier cover and lifecycle, not Skyrim pixels.
async page => {
  // The tab bar shows one group at a time: open the tab's group first, as a player does.
  const openTab=async name=>{const group=await page.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await page.locator('.wf-nav-group[data-group="'+group+'"]').click();const tab=page.getByRole('tab',{name,exact:true});if(await tab.getAttribute('aria-selected')!=='true')await tab.click();};
  page.setDefaultTimeout(5000);
  const checks = [];
  const check = (ok, name) => { if (!ok) throw new Error(name); checks.push(name); };
  const errors = [];
  page.on('pageerror', error => errors.push(error.message));
  await page.setViewportSize({ width: 3440, height: 1440 });
  await page.evaluate(() => {
    window.companionTest = { loads: [], rects: [], requests: [] };
    window.dovahhubLoadPersonPortrait = raw => companionTest.loads.push(JSON.parse(raw));
    window.dovahhubSetPeopleRect = raw => companionTest.rects.push(JSON.parse(raw));
    window.dovahhubSetPeopleCamera = () => {};
    window.dovahhubGetPeopleStatus = raw => companionTest.requests.push(JSON.parse(raw));
    window.dovahhubSetModules([]);
    document.documentElement.classList.add('is-native-3d');
    document.documentElement.dataset.theme = 'skyrim-pink';
    window.dovahhubSetCompanions({ companions: [
      { id: 'Test.esp|00000001', name: 'Lydia', refId: 123, loaded: true, portrait: '', portraitAuto: true,
        following: true, equipment: [], race: 'Nord', level: 53, location: 'Whiterun' },
      { id: 'Test.esp|00000002', name: 'Serana', refId: 124, loaded: true, portrait: '', portraitAuto: true,
        following: true, equipment: [], race: 'Nord', level: 53, location: 'Whiterun' }
    ] });
  });
  await openTab('Companions');
  await page.waitForFunction(() => companionTest.requests.length > 0);
  const first = await page.evaluate(() => companionTest.requests.at(-1).generation);
  const covered = () => page.evaluate(() => {
    const frame = document.getElementById('companion-portrait-frame');
    return frame.classList.contains('is-loading') && !document.getElementById('companion-portrait-placeholder').hidden &&
      document.querySelector('.hearth-shell').style.getPropertyValue('--hole-w') === '0px';
  });
  check(await covered(), 'loading closes the page mask and keeps its placeholder');
  check(await page.evaluate(() => companionTest.rects.some(rect => rect.visible)), 'native still receives visible placement and can initialize');
  check(await page.evaluate(() => companionTest.loads.some(load => load.refId === 123 && load.mode === 'body')), 'body load still requested');
  // Every theme is a Skyrim one, and themes.css draws the loading cover see-through: what hides the game while it loads is
  // the closed mask (--hole-w 0px, checked above), with the cover's placeholder shown over it.
  check(await page.locator('#companion-portrait-placeholder').evaluate(el => getComputedStyle(el).backgroundImage === 'none' && getComputedStyle(el).display !== 'none' &&
    document.querySelector('.hearth-shell').style.getPropertyValue('--hole-w') === '0px'), 'loading cover: shown over the closed mask, so the game never shows through');
  await page.screenshot({ path: 'output/playwright/companion-loading-3440.png' });
  await page.evaluate(generation => window.dovahhubPeopleStatus({ generation, status: 'Ready' }), first);
  check(await page.locator('#companion-portrait-placeholder').isHidden(), 'Ready hides placeholder');
  check(await page.evaluate(() => parseFloat(document.querySelector('.hearth-shell').style.getPropertyValue('--hole-w')) > 0), 'Ready reveals native frame');
  await page.locator('#companion-list button').filter({ hasText: 'Serana' }).click();
  await page.waitForFunction(first => companionTest.requests.at(-1).generation !== first, first);
  const second = await page.evaluate(() => companionTest.requests.at(-1).generation);
  check(await covered(), 'selection change covers the new carrier');
  await page.evaluate(generation => window.dovahhubPeopleStatus({ generation, status: 'Ready' }), first);
  check(await covered(), 'stale Ready cannot reveal next companion');
  await page.evaluate(generation => window.dovahhubPeopleStatus({ generation, status: 'Failed' }), second);
  check(await page.locator('#companion-portrait-frame').evaluate(el => !el.classList.contains('is-loading') && !el.classList.contains('is-live')), 'failure clears loading/live state');
  check(await page.locator('#companion-portrait-message').textContent() === 'No portrait set', 'failure keeps honest image/placeholder fallback');
  check(await page.evaluate(() => document.querySelector('.hearth-shell').style.getPropertyValue('--hole-w') === '0px'), 'failure closes native hole');
  await page.locator('#companion-list button').filter({ hasText: 'Lydia' }).click();
  await page.waitForFunction(second => companionTest.requests.at(-1).generation !== second, second);
  const third = await page.evaluate(() => companionTest.requests.at(-1).generation);
  await openTab('Journey');
  await page.evaluate(generation => window.dovahhubPeopleStatus({ generation, status: 'Ready' }), third);
  check(await page.evaluate(() => document.querySelector('.hearth-shell').style.getPropertyValue('--hole-w') === '0px'), 'leaving tab prevents late Ready exposing carrier elsewhere');
  await openTab('Companions');
  check(await page.evaluate(() => parseFloat(document.querySelector('.hearth-shell').style.getPropertyValue('--hole-w')) > 0), 're-enter reuses the already Ready retained model');
  await page.locator('#companion-list button').filter({ hasText: 'Serana' }).click();
  await page.waitForFunction(third => companionTest.requests.at(-1).generation !== third, third);
  for (const width of [3440, 1920]) {
    await page.setViewportSize({ width, height: width === 3440 ? 1440 : 1080 });
    check(await covered(), width + ' loading stays covered after resize');
    const rect = await page.locator('#companion-portrait-frame').boundingBox();
    check(rect.x >= 0 && rect.x + rect.width <= width && rect.height > 100, width + ' preview layout bounds');
    await page.screenshot({ path: 'output/playwright/companion-loading-' + width + '.png' });
  }
  const current = await page.evaluate(() => companionTest.requests.at(-1).generation);
  await page.evaluate(generation => window.dovahhubPeopleStatus({ generation, status: 'Ready' }), current);
  check(await page.evaluate(() => parseFloat(document.querySelector('.hearth-shell').style.getPropertyValue('--hole-w')) > 0), 're-enter Ready opens the current frame');
  check(errors.length === 0, 'no page exceptions');
  return { passed: checks.length, checks, errors };
}
