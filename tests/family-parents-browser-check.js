// setup: family-browser-setup.js; tab family
// Playwright CLI fixture; all actors/images below are simulated browser data.
async page => {
  const checks=[];
  const check=(value,name)=>{if(!value)throw new Error(name);checks.push(name);};
  // DHUB-239: portraits aren't in the page folder; the family tree asks native for each (dovahhubGetImage).
  await page.evaluate(()=>{
    const svg='<svg xmlns="http://www.w3.org/2000/svg" width="160" height="160"><rect width="160" height="160" fill="#30202a"/><circle cx="80" cy="55" r="25" fill="#a98b94"/><path d="M30 150v-20a50 50 0 0 1 100 0v20" fill="#a98b94"/></svg>';
    window.familyImageAsks=[];
    window.dovahhubGetImage=raw=>{const path=JSON.parse(raw).path;familyImageAsks.push(path);setTimeout(()=>window.dovahhubImageData({path,dataUrl:/^portraits\/family-test-/.test(path)?'data:image/svg+xml;base64,'+btoa(svg):null}),5);};
  });
  await page.evaluate(()=>{
    familyTestCalls.portraits=[];
    familyFixture.members.forEach(m=>{
      if(m.role!=='child')return;
      if([11,12].includes(m.id))m.otherParent=900;
      if(m.id===13)m.otherParent=901;
      if(m.otherParent){
        m.otherParentName=m.otherParent===100?'Spouse 1':'Elana Darkfire';
        m.otherParentInfo={actor:m.otherParent,name:m.otherParentName,location:m.otherParent===901?'Riften':'Hjertesten Hall',dead:false,disabled:false};
        m.otherParentPortrait='portraits/family-test-'+m.otherParent+'.png';m.otherParentPortraitKey='Test.esp:'+m.otherParent;
      }
    });
    window.dovahhubSetPortrait=raw=>familyTestCalls.portraits.push(JSON.parse(raw));
    window.dovahhubSetFamily(familyFixture);
  });
  check(await page.locator('.wf-family-parent').count()===3,'one parent card per exact parent reference, not per child/name');
  check(await page.locator('#family-count').textContent()==='3 spouses · 12 children','non-spouse parent cards do not change marriage/member counts');
  check(await page.locator('.wf-family-branch[data-parent="900"] .wf-family-children button').count()===2,'siblings grouped under their exact parent');
  check(await page.locator('.wf-family-branch[data-parent="901"] .wf-family-children button').count()===1,'same-name parents stay separate');
  check(await page.locator('.wf-family-branch[data-parent="0"] .wf-family-parent').count()===0,'unknown parent does not create an invented NPC card');
  const parent=page.locator('[data-meridian-id="family-parent-900"]');
  await parent.click();
  check(await page.locator('#family-details h2').textContent()==='Elana Darkfire','parent selection opens parent details');
  check(await page.locator('#family-details button').filter({hasText:'Edit family member'}).count()===0,'non-spouse parent is not editable/removable as a spouse');
  check(await page.evaluate(()=>document.activeElement.dataset.meridianId)==='family-parent-900','parent card retains keyboard/controller focus after rerender');
  check(await parent.locator('img').getAttribute('data-picture-for')==='portraits/family-test-900.png','parent uses the supplied People portrait');
  await page.waitForFunction(()=>/^blob:/.test(document.querySelector('[data-meridian-id="family-parent-900"] img')?.getAttribute('src')||''));
  check(await page.evaluate(()=>familyImageAsks.includes('portraits/family-test-900.png')),'the portrait comes from native, not the page folder');
  await page.locator('#family-details').getByRole('button',{name:'Set portrait',exact:true}).click();
  check(await page.evaluate(()=>familyTestCalls.portraits[0].id)==='Test.esp:900','portrait picker uses exact native parent key');
  await page.getByRole('button',{name:'Add family member',exact:true}).click();
  await page.locator('#family-name').fill('New family baby');
  await page.getByRole('button',{name:'Save to tree',exact:true}).click();
  check(await page.locator('#family-details h2').textContent()==='New family baby','adding from a parent selection selects the new member');
  await page.getByRole('button',{name:'Remove from tree',exact:true}).click();
  await page.getByRole('button',{name:'Confirm removal',exact:true}).click();
  await parent.click();
  await page.locator('#family-details').getByRole('button',{name:'Child 7',exact:true}).click();
  check(await page.locator('#family-details h2').textContent()==='Child 7','parent detail links select the correct child');
  await parent.focus();await page.keyboard.press('Enter');
  check(await page.locator('#family-details h2').textContent()==='Elana Darkfire','parent selection works through keyboard activation');
  await page.locator('[data-meridian-id="family-parent-100"]').click();
  await page.locator('#family-details').getByRole('button',{name:'Edit family member',exact:true}).click();
  check(await page.locator('#family-role').inputValue()==='spouse' && await page.locator('#family-name').inputValue()==='Spouse 1','spouse-parent editing targets existing spouse record');
  await page.getByRole('button',{name:'Cancel',exact:true}).click();
  const before=await page.evaluate(()=>familyTestCalls.changes.length);
  await page.evaluate(()=>{
    familyFixture.members.push({id:90,actor:0,name:'Unknown child',role:'child',stage:'baby',parentage:'unspecified',otherParent:902,otherParentName:'Unavailable parent',otherParentInfo:null});
    familyFixture.members.push({id:91,actor:0,name:'Unconfirmed parent',role:'child',stage:'baby',otherParent:0,otherParentName:'Elana Darkfire'});
    window.dovahhubSetFamily(familyFixture);
  });
  await page.locator('[data-meridian-id="family-parent-902"]').click();
  check((await page.locator('#family-details').textContent()).includes('NPC reference unavailable'),'unresolved parent reference is shown honestly');
  check(await page.locator('#family-details').getByRole('button',{name:'Set portrait',exact:true}).count()===0,'unresolved parent cannot invoke portrait picker');
  check(await page.locator('.wf-family-parent').count()===4,'a parent name without a reference is not guessed/matched');
  await page.evaluate(()=>{
    familyFixture.members.find(m=>m.otherParent===900).otherParentPortrait=null;
    familyFixture.members.find(m=>m.otherParent===900).otherParentName='<img src=x onerror=alert(1)>';
    window.dovahhubSetFamily(familyFixture);
  });
  check(await parent.locator('img').count()===0,'missing portrait uses initial fallback');
  check((await parent.textContent()).includes('<img src=x onerror=alert(1)>'),'parent names are literal text, not HTML');
  await page.evaluate(()=>{
    familyFixture.members.filter(m=>m.otherParent===900).forEach(m=>{m.otherParentName='Elana Darkfire';m.otherParentPortrait='portraits/family-test-900.png';});
    familyFixture.members=familyFixture.members.filter(m=>m.id<90);
    window.dovahhubSetFamily(familyFixture);
  });
  for(const [width,height] of [[3440,1440],[1920,1080]]){
    await page.setViewportSize({width,height});
    await page.locator('[data-meridian-id="family-parent-900"]').scrollIntoViewIfNeeded();
    await page.locator('[data-meridian-id="family-parent-900"]').click();
    const sizes=await page.evaluate(()=>{
      const tree=document.getElementById('family-tree'),side=document.querySelector('.wf-family-side');
      const card=document.querySelector('[data-meridian-id="family-parent-900"]').getBoundingClientRect();
      const child=document.querySelector('[data-meridian-id="family-11"]').getBoundingClientRect();
      return {contained:getComputedStyle(tree).overflowX==='auto',pageOverflow:document.documentElement.scrollWidth-innerWidth,sideOverflow:side.scrollWidth-side.clientWidth,parentWidth:card.width,childWidth:child.width};
    });
    check(sizes.contained && sizes.pageOverflow<=1 && sizes.sideOverflow<=1 && Math.abs(sizes.parentWidth-sizes.childWidth)<1,'wide tree scroll is contained; matching parent/child sizing at '+width+'x'+height);
    await page.screenshot({path:'output/playwright/family-parents-'+width+'.png'});
  }
  check(await page.evaluate(()=>familyTestCalls.changes.length)===before,'viewing parents/portraits does not mutate family records');
  await page.evaluate(()=>{familyFixture.epoch++;window.dovahhubSetFamily(familyFixture);});
  check(await page.locator('.wf-family-parent.is-selected').count()===0,'save boundary clears parent selection');
  await page.evaluate(()=>{familyFixture.members=familyFixture.members.filter(m=>m.otherParent!==900);window.dovahhubSetFamily(familyFixture);});
  check(await parent.count()===0,'removing the final child removes the derived parent card');
  await page.evaluate(()=>window.dovahhubSetFamily({available:false,epoch:100,members:[],providers:[]}));
  check(await page.locator('.wf-family-parent').count()===0,'no-save state has no stale parents');
  return checks;
}
