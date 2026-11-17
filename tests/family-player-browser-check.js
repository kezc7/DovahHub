// setup: family-browser-setup.js; family-player-browser-setup.js; tab family
async page => {
  // The tab bar shows one group at a time: open the tab's group first, as a player does.
  const openTab=async name=>{const group=await page.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await page.locator('.wf-nav-group[data-group="'+group+'"]').click();const tab=page.getByRole('tab',{name,exact:true});if(await tab.getAttribute('aria-selected')!=='true')await tab.click();};
  const checks=[];const check=(ok,name)=>{if(!ok)throw new Error(name);checks.push(name);};
  await page.waitForFunction(()=>document.querySelector('#family-player-portrait > span').hidden);
  check(await page.evaluate(()=>familyPlayerCalls.loads.some(x=>x.refId===20 && x.mode==='head')),'Family requests actual player head, not a generic NPC/export');
  check(await page.locator('#family-player-portrait').evaluate(el=>el.classList.contains('is-live')),'player card owns live portrait surface');
  check(await page.evaluate(()=>familyPlayerCalls.saves.length)===0,'player head never saves a shared FormID portrait');
  const before=await page.evaluate(()=>familyPlayerCalls.loads.length);
  await page.locator('[data-meridian-id="family-4"]').click();
  check(await page.evaluate(()=>familyPlayerCalls.loads.length)===before,'selecting a child repositions new DOM card without cloning/reloading head');
  check(await page.locator('#family-player-portrait > span').isHidden(),'ready state survives Family rerender');
  for(const [width,height] of [[3440,1440],[1920,1080]]) {
    await page.setViewportSize({width,height});
    await page.evaluate(()=>{document.getElementById('family-tree').scrollTop=0;window.dispatchEvent(new Event('resize'));});
    const box=await page.locator('#family-player-portrait').boundingBox();
    const rect=await page.evaluate(()=>familyPlayerCalls.rects.at(-1));
    check(rect.visible && Math.abs(rect.x-box.x)<2 && Math.abs(rect.y-box.y)<2 && Math.abs(rect.width-box.width)<2,'native head rectangle matches player card at '+width);
    await page.evaluate(()=>{const tree=document.getElementById('family-tree');tree.style.maxHeight='260px';tree.scrollTop=200;tree.dispatchEvent(new Event('scroll'));});
    check(await page.evaluate(()=>familyPlayerCalls.rects.at(-1).visible)===false,'scrolled/clipped player head hidden at '+width);
    await page.evaluate(()=>{const tree=document.getElementById('family-tree');tree.style.maxHeight='';tree.scrollTop=0;tree.dispatchEvent(new Event('scroll'));});
    check(await page.evaluate(()=>familyPlayerCalls.rects.at(-1).visible),'player head resumes on scroll back at '+width);
  }
  const oldGeneration=await page.evaluate(()=>peopleGeneration);
  await openTab('Journey');
  check(await page.evaluate(()=>familyPlayerCalls.rects.at(-1).visible)===false,'leaving Family hides shared head');
  check(await page.evaluate(()=>familyPlayerCalls.loads.at(-1).refId)===0,'leaving Family clears native head');
  const hiddenLoads=await page.evaluate(()=>familyPlayerCalls.loads.length);
  await page.evaluate(g=>{window.dovahhubPeopleStatus({generation:g,status:'Ready'});window.dovahhubSetFamily(JSON.parse(JSON.stringify(familyFixture)));},oldGeneration);
  check(await page.evaluate(()=>familyPlayerCalls.loads.length)===hiddenLoads && !(await page.evaluate(()=>familyPlayerCalls.rects.at(-1).visible)),'old callbacks/background Family snapshots cannot show head over another tab');
  await openTab('Family');
  await page.waitForFunction(()=>document.querySelector('#family-player-portrait > span').hidden);
  check(await page.evaluate(()=>familyPlayerCalls.loads.at(-1).refId)===20,'re-entering Family reloads correct player head');
  await page.evaluate(()=>{familyFixture.epoch++;familyFixture.player.name='Another character';window.dovahhubSetFamily(JSON.parse(JSON.stringify(familyFixture)));});
  await page.waitForFunction(()=>document.querySelector('#family-player-portrait > span').hidden);
  check((await page.locator('.wf-family-player').textContent()).includes('Another character'),'save boundary refreshes player card identity');
  await page.evaluate(()=>{familyPlayerStatus='NoHead';window.dovahhubSetFamily(JSON.parse(JSON.stringify(familyFixture)));});
  await page.waitForFunction(()=>document.querySelector('#family-player-portrait').title.includes('unavailable'));
  check(await page.locator('#family-player-portrait > span').isVisible() && !(await page.evaluate(()=>familyPlayerCalls.rects.at(-1).visible)),'missing player head restores initial and closes native hole');
  await page.screenshot({path:'output/playwright/family-player-fallback-1920.png'});
  await page.evaluate(()=>window.dovahhubSetFamily({available:false,epoch:99,player:{name:'Your character',refId:0,loaded:false},members:[],providers:[]}));
  check(await page.locator('#family-player-portrait').count()===0 && !(await page.evaluate(()=>familyPlayerCalls.rects.at(-1).visible)),'no-save state removes player card and native portrait');
  return checks;
}
