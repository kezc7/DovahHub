// Browser fixtures only: real Skyrim equipment/model rendering is not simulated proof.
async page=>{
  // The tab bar shows one group at a time: open the tab's group first, as a player does.
  const openTab=async name=>{const group=await page.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await page.locator('.wf-nav-group[data-group="'+group+'"]').click();const tab=page.getByRole('tab',{name,exact:true});if(await tab.getAttribute('aria-selected')!=='true')await tab.click();};
  const checks=[],errors=[];const check=(ok,name)=>{if(!ok)throw new Error(name);checks.push(name);};page.on('pageerror',e=>errors.push(e.message));
  await page.evaluate(()=>{
    window.dovahhubSetModules([]);document.documentElement.dataset.theme='skyrim-pink';
    window.gearFixture={companions:[
      {id:'Test.esp|1',name:'Lydia',race:'Nord',level:50,following:true,essential:true,loaded:false,refId:1,location:'Ghoruun Hall',sourcePlugin:'Test.esp',formId:'00000001',portrait:'',health:{current:751,max:751},magicka:{current:50,max:50},stamina:{current:214,max:214},equipment:[
        {name:'Daedric Boots of Major Strength',category:'Apparel'},{name:'Daedric Armor of Major Health',category:'Apparel'},{name:'Daedric Gauntlets of the Major Champion',category:'Apparel'},{name:'Daedric Sigil Sword',category:'Weapons'},{name:'Daedric Helmet of Major Health',category:'Apparel'},{name:'Gold Ring',category:'Apparel'}]},
      {id:'Test.esp|2',name:'Serana',race:'Nord',following:true,loaded:false,refId:2,equipment:[{name:'Vampire Royal Armor',category:'Apparel'}]},
      {id:'Test.esp|3',name:'Unarmed companion',following:true,loaded:false,refId:3,equipment:[]}
    ]};window.dovahhubSetCompanions(structuredClone(gearFixture));
  });
  await openTab('Companions');
  const list=page.locator('#companion-equipment');
  check(await list.evaluate(n=>n.tagName==='UL'&&n.closest('#companion-portrait-panel')!==null),'equipment is a semantic list in Status sidebar');
  check(await page.locator('#companion-detail-panel #companion-equipment').count()===0,'old centre equipment tiles removed');
  check(await list.locator('li').allTextContents().then(names=>names.length===6&&names[0]==='Daedric Boots of Major Strength'&&names[5]==='Gold Ring'),'all supplied gear names retained in snapshot order');
  check(await list.locator('button,img,svg,.hearth-gear-tile').count()===0,'plain read-only text rows, no tile/image/action widgets');
  for(const [width,height]of [[3440,1440],[1920,1080]]){
    await page.setViewportSize({width,height});
    const layout=await page.evaluate(()=>{
      const panel=document.getElementById('companion-portrait-panel'),stats=panel.querySelector('.hearth-stats').getBoundingClientRect(),gear=panel.querySelector('.wf-companion-gear').getBoundingClientRect(),portrait=document.getElementById('companion-portrait-frame').getBoundingClientRect();
      return {below:gear.top>stats.bottom,noOverflow:panel.scrollWidth<=panel.clientWidth+1&&document.documentElement.scrollWidth<=innerWidth+1,portrait:portrait.width>100&&portrait.height>100,rows:[...panel.querySelectorAll('.hearth-stat')].every(n=>n.getBoundingClientRect().height>20)};
    });
    check(layout.below&&layout.noOverflow&&layout.portrait&&layout.rows,'Status, gear and preview fit without horizontal overflow at '+width);
    await page.screenshot({path:'output/playwright/companion-gear-'+width+'.png'});
  }
  await page.locator('#companion-list button').filter({hasText:'Serana'}).click();
  check(await list.locator('li').allTextContents().then(names=>names.length===1&&names[0]==='Vampire Royal Armor'),'changing companion replaces the gear list');
  await page.locator('#companion-list button').filter({hasText:'Unarmed companion'}).click();
  check(await list.textContent()==='No equipped gear reported.','empty equipment remains honest');
  await page.evaluate(()=>{gearFixture.companions[0].equipment=Array.from({length:28},(_,i)=>({name:i===0?'A'.repeat(150):'Equipped item '+(i+1),category:'Apparel'}));window.dovahhubSetCompanions(structuredClone(gearFixture));});
  await page.locator('#companion-list button').filter({hasText:'Lydia'}).click();
  check(await list.locator('li').count()===28,'large equipment lists keep every item');
  check(await page.locator('#companion-portrait-panel').evaluate(n=>n.scrollHeight>n.clientHeight&&n.scrollWidth<=n.clientWidth+1),'large list scrolls in sidebar and long unbroken names wrap');
  await list.focus();
  check(await list.evaluate(n=>document.activeElement===n),'read-only list is reachable for keyboard/controller scrolling');
  await list.locator('li').last().scrollIntoViewIfNeeded();
  check(await list.locator('li').last().isVisible(),'last equipped item remains reachable');
  await page.evaluate(()=>{gearFixture.companions[0].equipment=[{name:'<img src=x onerror=alert(1)>',category:'Apparel'}];window.dovahhubSetCompanions(structuredClone(gearFixture));});
  check(await list.locator('img').count()===0&&await list.textContent()==='<img src=x onerror=alert(1)>','item names render as text, never executable HTML');
  await page.evaluate(()=>window.dovahhubSetCompanions({companions:[]}));
  check(await list.locator('li').count()===0&&await page.locator('#companion-detail-name').textContent()==='Select a companion','no selection clears stale equipment');
  check(errors.length===0,'no page exceptions');
  return checks;
}
