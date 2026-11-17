// setup: people-cleanup-browser-setup.js; tab people
async page => {
  // The tab bar shows one group at a time: open the tab's group first, as a player does.
  const openTab=async name=>{const group=await page.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await page.locator('.wf-nav-group[data-group="'+group+'"]').click();const tab=page.getByRole('tab',{name,exact:true});if(await tab.getAttribute('aria-selected')!=='true')await tab.click();};
  const checks=[];const check=(ok,name)=>{if(!ok)throw new Error(name);checks.push(name);};
  const people=page.locator('[data-route-panel="people"]');
  check(await people.locator('.wf-rank-select,.wf-rank-label,.wf-rank-new').count()===0,'People has no rank editing section');
  check(await people.locator('.hearth-companion-portrait-column .hearth-bridge-note').count()===0,'no helper copy below People portrait actions');
  check(await page.locator('#person-fact-relationship').textContent()==='Friend','existing relationship fact stays visible');
  check(await page.locator('#person-related').isVisible(),'Related People remains');
  await page.locator('#person-set-portrait').click();
  check(await page.evaluate(()=>peopleCleanupCalls.portraits[0].id)==='Test.esp:123','Set Portrait still calls native for exact selected person');
  check(await page.locator('#person-carousel,#person-portrait-prev,#person-portrait-next').count()===0,'People offers one portrait without a carousel');
  await page.locator('#person-choices').getByRole('button',{name:'Exclude',exact:true}).click();
  await people.getByRole('button',{name:/Hidden/}).click();
  await page.locator('#person-choices').getByRole('button',{name:'Include',exact:true}).click();
  await people.getByRole('button',{name:/^All/}).click();
  check(await people.locator('.wf-rank-select').count()===0,'rank controls stay absent after Include/Exclude rerenders');
  await openTab('Relationships');
  const rank=page.locator('[data-route-panel="relationships"] .wf-rank-select');
  check(await rank.count()===1 && await rank.isVisible(),'Relationships retains rank picker');
  await rank.click();check(await page.locator('.wf-rank-menu .wf-select-option[data-rank-value="Trusted"]').count()===1,'existing custom rank remains selectable (in the list the rank button opens, DHUB-128)');await page.keyboard.press('Escape');
  await rank.selectOption('Ally');
  check(await page.evaluate(()=>peopleCleanupCalls.prefs.at(-1).rank)==='Ally','Relationships rank changes still use existing native bridge');
  check(await page.locator('#relationship-body .wf-rel-profile .wf-rel-kicker').textContent()==='Ally','Relationships manual rank has no set-by-you annotation');
  await rank.selectOption('__new');
  check(await page.getByRole('textbox',{name:'New rank name',exact:true}).isVisible(),'custom rank creation stays on Relationships');
  await page.getByRole('button',{name:'Cancel',exact:true}).click();
  await openTab('People');
  check(await page.locator('#person-fact-relationship').textContent()==='Ally','People still reflects Relationships changes without explanatory suffix');
  for(const [width,height] of [[3440,1440],[1920,1080]]) {
    await page.setViewportSize({width,height});
    check(await people.locator('.wf-rank-select,.hearth-companion-portrait-column .hearth-bridge-note').count()===0,'removed content stays absent at '+width);
    await page.screenshot({path:'output/playwright/people-cleanup-'+width+'.png'});
  }
  return checks;
}
