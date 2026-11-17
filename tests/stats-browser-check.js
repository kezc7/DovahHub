// Playwright CLI fixture. Simulates native snapshots; does not execute Skyrim.
async page => {
  // The tab bar shows one group at a time: open the tab's group first, as a player does.
  const openTab=async name=>{const group=await page.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await page.locator('.wf-nav-group[data-group="'+group+'"]').click();const tab=page.getByRole('tab',{name,exact:true});if(await tab.getAttribute('aria-selected')!=='true')await tab.click();};
  const checks = [];
  const check = (ok, name) => { if (!ok) throw new Error(name); checks.push(name); };
  const errors = [];
  page.on('pageerror', error => errors.push(error.message));
  await page.setViewportSize({ width: 3440, height: 1440 });
  await page.evaluate(() => {
    window.statsTestRequests = 0;
    window.dovahhubGetStats = () => { window.statsTestRequests++; };
    window.dovahhubSetModules([]);
    document.documentElement.dataset.theme = 'skyrim-pink';
    const general = [
      ['Locations Discovered', 764], ['Dungeons Cleared', 105], ['Days Passed', 223],
      ['Hours Slept', 25], ['Hours Waiting', 1637], ['Standing Stones Found', 7],
      ['Gold Found', 2327677], ['Most Gold Carried', 500292], ['Chests Looted', 1020],
      ['Skill Increases', 1159], ['Skill Books Read', 99], ['Food Eaten', 5],
      ['Training Sessions', 85], ['Books Read', 1249], ['Horses Owned', 2], ['Houses Owned', 9],
      ['Stores Invested In', 0], ['Barters', 1385], ['Persuasions', 10], ['Bribes', 4],
      ['Intimidations', 4], ['Diseases Contracted', 18], ['Days as a Vampire', 0],
      ['Days as a Werewolf', 0], ['Necks Bitten', 0], ['Vampirism Cures', 0],
      ['Werewolf Transformations', 0], ['Mauls', 0]
    ];
    window.statsTestPayload = { available: true, entries: general.map(([name, value]) => ({ name, label: name, value, category: 'General' })) };
    [['Quest', 'Quests Completed', 143], ['Combat', 'People Killed', 1113],
      ['Magic', 'Spells Learned', 460], ['Crafting', 'Potions Mixed', 193],
      ['Crime', 'Largest Bounty', 2040]].forEach(([category, name, value]) => {
      statsTestPayload.entries.push({ category, name, label: name, value });
    });
    window.dovahhubSetStats(statsTestPayload);
  });
  await openTab('Stats');
  check(await page.evaluate(() => statsTestRequests) === 1, 'tab entry requests one snapshot');
  check(await page.getByRole('region', { name: 'DovahHub stats', exact: true }).isVisible(), 'Stats is a core tab with no optional modules');
  check(await page.locator('#stats-list .wf-stats-row').count() === 28, 'all General numeric counters render');
  check((await page.locator('#stats-list').textContent()).includes('2,327,677'), 'large counters formatted');
  check(await page.locator('#stats-list .wf-stats-row').filter({ hasText: 'Stores Invested In' }).locator('dd').textContent() === '0', 'real zero preserved');
  await page.waitForFunction(() => !!document.querySelector('#stats-rail .is-selected').dataset.meridianRight);
  check(await page.locator('#stats-list .wf-stats-row').first().getAttribute('data-meridian-left') !== null, 'controller list links back to category rail');
  const scroll = await page.locator('#stats-list').evaluate(el => {
    el.scrollTop = el.scrollHeight;
    return { top: el.scrollTop, height: el.clientHeight, total: el.scrollHeight };
  });
  check(scroll.top > 0 && scroll.total > scroll.height, 'General list scrolls instead of clipping');
  // The Quest category's button and title read "Quests".
  for (const category of ['Quests', 'Combat', 'Magic', 'Crafting', 'Crime']) {
    await page.getByRole('navigation', { name: 'Stats categories' }).getByRole('button', { name: category, exact: true }).click();
    check(await page.locator('#stats-title').textContent() === category &&
      await page.locator('#stats-list .wf-stats-row').count() === 1, category + ' filter');
  }
  check(await page.evaluate(() => statsTestRequests) === 1, 'category switches are local/read-only');
  await page.getByRole('navigation', { name: 'Stats categories' }).getByRole('button', { name: 'General', exact: true }).click();
  check(await page.locator('#stats-list').evaluate(el => el.scrollTop) === 0, 'category switch resets scrolling');
  for (const width of [3440, 1920]) {
    await page.setViewportSize({ width, height: width === 3440 ? 1440 : 1080 });
    const bounds = await page.evaluate(() => {
      const panel = document.querySelector('[data-route-panel="stats"]');
      const list = document.getElementById('stats-list');
      const nav = document.querySelector('.hearth-routes');
      const rect = panel.getBoundingClientRect();
      const tab = document.querySelector('[data-route="stats"]').getBoundingClientRect();
      return { width: innerWidth, right: rect.right, bottom: rect.bottom, height: innerHeight,
        horizontalOverflow: list.scrollWidth > list.clientWidth,
        navOverflow: nav.scrollWidth > nav.clientWidth + 1, tabLeft: tab.left, tabRight: tab.right };
    });
    check(bounds.right <= width && bounds.bottom <= bounds.height && !bounds.horizontalOverflow &&
      !bounds.navOverflow && bounds.tabLeft >= 0 && bounds.tabRight <= width, width + ' layout bounds');
    await page.screenshot({ path: 'output/playwright/stats-' + width + '.png' });
  }
  await page.evaluate(() => window.dovahhubSetStats({ available: true, entries: [
    { name: 'Safe', label: '<img src=x onerror=alert(1)>', category: 'General', value: 4294967295 },
    null, { name: 'Negative', label: 'bad', category: 'General', value: -1 },
    { name: 'Fraction', label: 'bad', category: 'General', value: 1.5 },
    { name: 'Overflow', label: 'bad', category: 'General', value: 4294967296 },
    { name: 'Internal', label: 'bad', category: 'Other', value: 6 }
  ] }));
  check(await page.locator('#stats-list .wf-stats-row').count() === 1 &&
    await page.locator('#stats-list img').count() === 0, 'safe labels and invalid entries rejected');
  check((await page.locator('#stats-list').textContent()).includes('4,294,967,295'), 'full uint32 value retained');
  for (const reason of ['Load a save to view stats.', 'Stats currently requires Skyrim Steam 1.6.1170.']) {
    await page.evaluate(reason => window.dovahhubSetStats({ available: false, reason, entries: [] }), reason);
    check(await page.locator('#stats-status').isVisible() && await page.locator('#stats-status').textContent() === reason &&
      await page.locator('#stats-list .wf-stats-row').count() === 0, reason);
  }
  await page.evaluate(() => window.dovahhubSetStats(null));
  check(await page.locator('#stats-status').textContent() === 'Stats are unavailable.', 'missing payload clears old character');
  await page.evaluate(() => window.dovahhubSetStats({ available: true, entries: [] }));
  check(await page.locator('#stats-status').textContent() === 'No counters in this category.', 'empty snapshot is honest');
  await page.evaluate(() => window.dovahhubSetStats({ available: true, entries: [{ name: 'Gold Found', label: 'Gold Found', category: 'General', value: 12 }] }));
  check(await page.locator('#stats-list .wf-stats-row').count() === 1 &&
    await page.locator('#stats-list dd').textContent() === '12', 'new save replaces old counters');
  await openTab('Journey');
  await openTab('Stats');
  const requests = await page.evaluate(() => statsTestRequests);
  check(requests === 2, 're-enter refreshes snapshot (' + requests + ' requests)');
  check(errors.length === 0, 'no page exceptions');
  await page.evaluate(() => window.dovahhubSetStats(statsTestPayload));
  return { passed: checks.length, checks, errors, scroll };
}
