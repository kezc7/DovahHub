async page => {
  const checks=[];const check=(ok,name)=>{if(!ok)throw new Error(name);checks.push(name);};
  const people=page.locator('[data-route-panel="people"]');
  check(await people.locator('.wf-rank-select,.wf-rank-label,.wf-rank-new').count()===0,'People has no rank editing section');
  check(await people.locator('.hearth-companion-portrait-column .hearth-bridge-note').count()===0,'no helper copy below People portrait actions');
  check(await page.locator('#person-fact-relationship').textContent()==='Friend','existing relationship fact stays visible');
  check(await page.locator('#person-related').isVisible(),'Related People remains');
  await page.locator('#person-set-portrait').click();
  check(await page.evaluate(()=>peopleCleanupCalls.portraits[0].id)==='Test.esp:123','Set Portrait still calls native for exact selected person');
  await page.locator('#person-portrait-next').click();
  check(await page.locator('#person-portrait-counter').textContent()==='2 / 2 · Full body','full-body carousel works without removed helper element');
  await page.locator('#person-choices').getByRole('button',{name:'Exclude',exact:true}).click();
  await people.getByRole('button',{name:/Hidden/}).click();
  await page.locator('#person-choices').getByRole('button',{name:'Include',exact:true}).click();
  await people.getByRole('button',{name:/^All/}).click();
  check(await people.locator('.wf-rank-select').count()===0,'rank controls stay absent after Include/Exclude rerenders');
  await page.getByRole('tab',{name:'Relationships',exact:true}).click();
  const rank=page.locator('[data-route-panel="relationships"] .wf-rank-select');
  check(await rank.count()===1 && await rank.isVisible(),'Relationships retains rank picker');
  check(await rank.locator('option[value="Trusted"]').count()===1,'existing custom rank remains selectable');
  await rank.selectOption('Ally');
  check(await page.evaluate(()=>peopleCleanupCalls.prefs.at(-1).rank)==='Ally','Relationships rank changes still use existing native bridge');
  check(await page.locator('#relationship-body .wf-rel-profile .wf-rel-kicker').textContent()==='Ally','Relationships manual rank has no set-by-you annotation');
  await rank.selectOption('__new');
  check(await page.getByRole('textbox',{name:'New rank name',exact:true}).isVisible(),'custom rank creation stays on Relationships');
  await page.getByRole('button',{name:'Cancel',exact:true}).click();
  await page.getByRole('tab',{name:'People',exact:true}).click();
  check(await page.locator('#person-fact-relationship').textContent()==='Ally','People still reflects Relationships changes without explanatory suffix');
  for(const [width,height] of [[3440,1440],[1920,1080]]) {
    await page.setViewportSize({width,height});
    check(await people.locator('.wf-rank-select,.hearth-companion-portrait-column .hearth-bridge-note').count()===0,'removed content stays absent at '+width);
    await page.screenshot({path:'output/playwright/people-cleanup-'+width+'.png'});
  }
  return checks;
}
