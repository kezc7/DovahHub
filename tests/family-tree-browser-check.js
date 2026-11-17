// setup: family-browser-setup.js
// Simulated browser data only; not a Skyrim rendering test.
async page => {
  // The tab bar shows one group at a time: open the tab's group first, as a player does.
  const openTab=async name=>{const group=await page.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await page.locator('.wf-nav-group[data-group="'+group+'"]').click();const tab=page.getByRole('tab',{name,exact:true});if(await tab.getAttribute('aria-selected')!=='true')await tab.click();};
  const checks=[];
  const check=(ok,name)=>{if(!ok)throw new Error(name);checks.push(name);};
  const errors=[];page.on('pageerror',e=>errors.push(e.message));
  await openTab('Family');
  await page.evaluate(()=>{
    familyFixture.members=familyFixture.members.filter(m=>[4,5,6,7].includes(m.id));
    familyFixture.members.forEach((m,i)=>{m.otherParent=i===3?900:0;m.otherParentName=i===3?'Elana Darkfire':'Unspecified';});
    window.dovahhubSetFamily(familyFixture);
  });
  for(const [width,height] of [[3440,1440],[1920,1080]]){
    await page.setViewportSize({width,height});
    const layout=await page.evaluate(()=>{
      const box=n=>n.getBoundingClientRect();
      const root=box(document.querySelector('.wf-family-player'));
      const parent=box(document.querySelector('.wf-family-parent'));
      const kids=[...document.querySelectorAll('.wf-family-child')].map(box);
      const tree=document.getElementById('family-tree');
      const stem=getComputedStyle(document.querySelector('.wf-family-couple'),'::after');
      const branch=box(document.querySelector('.wf-family-branch'));
      return {same:Math.abs(root.top-parent.top)<1,below:kids.every(k=>k.top>parent.bottom),kidRow:kids.every(k=>Math.abs(k.top-kids[0].top)<1),
        fits:tree.scrollHeight<=tree.clientHeight+1&&tree.scrollWidth<=tree.clientWidth+1,
        connected:Math.abs(root.right+parseFloat(stem.width)-branch.left)<2,overflow:document.documentElement.scrollWidth-innerWidth};
    });
    check(layout.same && layout.below && layout.kidRow,'parents share a generation; children aligned below at '+width);
    check(layout.fits && layout.overflow<=1,'four-child tree fits inside the panel at '+width);
    check(layout.connected,'player link joins the family branch without gaps at '+width);
    await page.screenshot({path:'output/playwright/family-tree-'+width+'.png'});
  }
  check(await page.locator('.wf-family-player').count()===1,'one actual player portrait');
  check(await page.locator('.wf-family-unknown-branch .wf-family-parent').count()===0,'unknown parentage is a label, not an invented person');
  const before=await page.evaluate(()=>familyTestCalls.changes.length);
  await page.locator('[data-meridian-id="family-7"]').click();
  check(await page.locator('#family-details h2').textContent()==='Child 3','child selection still opens correct details');
  await page.locator('[data-meridian-id="family-parent-900"]').click();
  check(await page.locator('#family-details h2').textContent()==='Elana Darkfire','other-parent selection remains functional');
  check(await page.evaluate(()=>familyTestCalls.changes.length)===before,'tree browsing does not alter records');
  await page.evaluate(()=>{
    familyFixture.members=Array.from({length:12},(_,i)=>({id:i+20,name:'Child '+i,role:'child',stage:'child',otherParent:i<6?900:901,otherParentName:'Same name'}));
    familyFixture.members.push({id:1,actor:900,name:'Same name',role:'spouse'},{id:2,actor:902,name:'Separate spouse',role:'spouse'});
    window.dovahhubSetFamily(familyFixture);
  });
  check(await page.locator('.wf-family-child').count()===12,'all twelve child records retained');
  check(await page.locator('.wf-family-parent').count()===2,'same-name parents remain separate exact-reference branches');
  check(await page.locator('[data-meridian-id="family-1"]').count()===0 && await page.locator('[data-meridian-id="family-parent-900"]').count()===1,'spouse-parent appears only once, through its existing record');
  check(await page.locator('.wf-family-spouse-branch').count()===1 && await page.locator('.wf-family-spouse-branch .wf-family-children').count()===0,'spouse without confirmed children gets no invented descendants');
  await page.locator('[data-meridian-id="family-31"]').click();
  check(await page.locator('#family-details h2').textContent()==='Child 11','wide tree scrolls to the last child');
  check(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth+1),'wide branches do not overflow the app shell');
  await page.locator('[data-meridian-id="family-parent-900"]').click();
  await page.locator('#family-details').getByRole('button',{name:'Remove from tree',exact:true}).click();
  check(await page.locator('#family-details').getByRole('button',{name:'Confirm removal',exact:true}).count()===1,'spouse-parent removal still requires confirmation');
  await page.locator('#family-details').getByRole('button',{name:'Confirm removal',exact:true}).click();
  check(await page.evaluate(()=>!familyFixture.members.some(m=>m.id===1)) && await page.locator('[data-meridian-id="family-parent-900"]').count()===1,'removing spouse record preserves independently recorded parentage');
  check(errors.length===0,'no page exceptions');
  return checks;
}
