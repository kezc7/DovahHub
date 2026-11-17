// Native OBody getter and lifecycle replies are simulated, not Skyrim execution.
async page=>{
  // The tab bar shows one group at a time: open the tab's group first, as a player does.
  const openTab=async name=>{const group=await page.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await page.locator('.wf-nav-group[data-group="'+group+'"]').click();const tab=page.getByRole('tab',{name,exact:true});if(await tab.getAttribute('aria-selected')!=='true')await tab.click();};
  const checks=[];const check=(ok,name)=>{if(!ok)throw Error(name);checks.push(name);};
  const row=page.locator('#person-obody-row'),value=page.locator('#person-obody-preset');
  const choose=id=>page.locator('#people-list [data-id="'+id+'"]').click();
  const reply=async(preset,status='ready',request=null)=>page.evaluate(({preset,status,request})=>{
    window.dovahhubOBodyPreset({...request||obodyCalls.at(-1),status,preset});
  },{preset,status,request});
  await page.evaluate(()=>{
    window.obodyCalls=[];window.obodyWrites=[];
    window.dovahhubGetOBodyPreset=raw=>obodyCalls.push(JSON.parse(raw));
    window.dovahhubSetPersonPrefs=raw=>obodyWrites.push(raw);
    window.dovahhubLoadPersonPortrait=()=>{};
    window.dovahhubSetModules([]);
    document.documentElement.dataset.theme='skyrim-pink';
    window.obodyPeople=[{id:'Test.esp|000001',refId:123,name:'Ada',female:true,race:'Nord',relationship:'Friend'},
      {id:'Test.esp|000002',refId:456,name:'Bryn',female:false,race:'Nord',relationship:'Ally'}];
    window.dovahhubSetPeople({people:obodyPeople});
  });
  await openTab('People');
  check(await row.isHidden(),'absent OBody hides row');
  check(await page.evaluate(()=>obodyCalls.length)===0,'absent OBody makes no lookup');
  await page.evaluate(()=>window.dovahhubSetPeople({obodyAvailable:true,people:obodyPeople}));
  check(await row.isVisible() && await value.textContent()==='Reading preset…','available OBody shows loading row');
  check(await page.evaluate(()=>obodyCalls.length===1&&obodyCalls[0].id==='Test.esp|000001'&&obodyCalls[0].refId===123),'only selected reference is queried');
  await reply('Preset "A" & <b>not markup</b>');
  check(await value.textContent()==='Preset "A" & <b>not markup</b>'&&await value.locator('b').count()===0,'preset names displayed literally and safely');
  const old=await page.evaluate(()=>obodyCalls.at(-1));
  await choose('Test.esp|000002');
  check(await value.textContent()==='Reading preset…','changing person clears previous preset immediately');
  await reply('Old Ada','ready',old);
  check(await value.textContent()==='Reading preset…','late reply for previous person ignored');
  await reply('');
  check(await value.textContent()==='None assigned','successful empty result means None assigned');
  await choose('Test.esp|000001');
  await reply('Ignored','failed');
  check(await value.textContent()==='Unavailable','failed lookup is not mislabeled unassigned');
  await choose('Test.esp|000002');
  await reply('Ignored','unavailable');
  check(await row.isHidden(),'missing getter response hides row');
  await choose('Test.esp|000001');
  const sameActorOld=await page.evaluate(()=>obodyCalls.at(-1));
  await choose('Test.esp|000002');await choose('Test.esp|000001');
  await reply('Stale same person','ready',sameActorOld);
  check(await value.textContent()==='Reading preset…','A-B-A selection rejects older same-actor generation');
  await reply('Ada current');
  check(await value.textContent()==='Ada current','latest generation accepted');
  const valid=await page.evaluate(()=>obodyCalls.at(-1));
  await reply('Wrong reference','ready',{...valid,refId:456});
  check(await value.textContent()==='Ada current','mismatched reference ignored');
  await openTab('Relationships');
  check(await row.isHidden(),'leaving People clears row');
  const before=await page.evaluate(()=>obodyCalls.length);
  await page.evaluate(()=>window.dovahhubSetPeople({obodyAvailable:true,people:obodyPeople}));
  check(await page.evaluate(()=>obodyCalls.length)===before,'hidden People snapshot does not query every person');
  await reply('Late hidden','ready',valid);
  check(await row.isHidden(),'hidden-tab reply ignored');
  await openTab('People');
  check(await page.evaluate(()=>obodyCalls.length)===before+1,'entering People refreshes selected preset');
  const closing=await page.evaluate(()=>obodyCalls.at(-1));
  await page.evaluate(()=>window.dovahhubClosed());
  await reply('Late closed','ready',closing);
  check(await row.isHidden(),'close invalidates outstanding reply');
  await page.evaluate(()=>{window.dovahhubOpening('');window.dovahhubSetPeople({obodyAvailable:true,people:obodyPeople});});
  await reply('After reopen');
  check(await value.textContent()==='After reopen','fresh open snapshot can resolve preset');
  await page.locator('#people-search').fill('nobody');
  await row.waitFor({state:'hidden'});
  check(await row.isHidden(),'empty People selection hides row');
  await page.locator('#people-search').fill('');
  await page.locator('#people-list [data-id="Test.esp|000001"]').waitFor();
  await page.evaluate(()=>window.dovahhubSetPeople({people:obodyPeople}));
  await reply('Old save','ready',closing);
  check(await row.isHidden(),'new unavailable snapshot cannot inherit previous preset');
  await page.evaluate(()=>{delete window.dovahhubGetOBodyPreset;window.dovahhubSetPeople({obodyAvailable:true,people:obodyPeople});});
  check(await row.isHidden(),'missing web-native bridge safely hides row');
  await page.evaluate(()=>{
    window.dovahhubGetOBodyPreset=raw=>obodyCalls.push(JSON.parse(raw));
    window.dovahhubSetPeople({obodyAvailable:true,people:[{...obodyPeople[0],refId:0}]});
  });
  check(await value.textContent()==='Unavailable','unresolved actor shown honestly as unavailable');
  await page.evaluate(()=>window.dovahhubSetPeople({obodyAvailable:true,people:obodyPeople}));
  await reply('Example OBody Preset — A long but legitimate assigned body preset name');
  for(const [width,height] of [[3440,1440],[1920,1080]]){
    await page.setViewportSize({width,height});
    check(await row.isVisible(),'preset row visible at '+width);
    const order=await row.evaluate(el=>el.previousElementSibling.querySelector('dd').id);
    check(order==='person-fact-gender','preset row follows Gender at '+width);
    await page.screenshot({path:'output/playwright/obody-preset-'+width+'.png'});
  }
  check(await page.evaluate(()=>obodyWrites.length)===0,'lookups never send rank or actor changes');
  return checks;
}
