// Browser checks against the current UI with simulated game data. Optional baseline CSS on
// 127.0.0.1:5184 enables before/after geometry checks.
async page => {
  const checks=[];const check=(ok,name)=>{if(!ok)throw Error(name);checks.push(name);};
  const errors=[];page.on('pageerror',e=>errors.push(e.message));
  await page.setViewportSize({width:3440,height:1440});
  // Distinct URLs keep Chromium's parsed stylesheet cache from mixing the
  // baseline response with the current page (the production URLs are unchanged).
  await page.evaluate(()=>Promise.all(Array.from(document.querySelectorAll('link[rel="stylesheet"]')).filter(link=>/\/(hearth-shell|nordic|themes)\.css/.test(link.href)).map(link=>new Promise(resolve=>{link.onload=resolve;link.href=link.href.split('?')[0]+'?polish-current';}))));
  const setup=async p=>p.evaluate(()=>{
    window.dovahhubSetModules([]);
    window.polishReads=[];
    window.dovahhubLibraryAction=raw=>{const r=JSON.parse(raw);polishReads.push(r);if(r.action==='text')window.dovahhubSetLibraryText({formId:r.formId,text:'First pages\nA familiar Skyrim book.'});};
    window.dovahhubSetLibrary({books:[{formId:'10',name:'A Journal',category:'Journals',source:'Skyrim.esm'},{formId:'20',name:'B Note',category:'Notes',source:'Test.esp'}]});
    window.polishStats={available:true,entries:[{name:'Gold Found',label:'Gold Found',value:123456,category:'General'},{name:'Locations Discovered',label:'Locations Discovered',value:764,category:'General'},{name:'Quests Completed',label:'Quests Completed',value:123,category:'Quest'}]};
    window.dovahhubSetStats(polishStats);
    window.polishPeople=Array.from({length:16},(_,i)=>({id:'Test:'+i,refId:100+i,name:'Person '+String(i).padStart(2,'0'),race:'Nord',female:i%2===0,relationship:i<2?'Wives':i<12?'Lover':'Friend',relationshipAuto:'Friend'}));
    window.dovahhubSetPeople({customRanks:['Wives'],people:polishPeople});
    window.dovahhubLoadPersonPortrait=()=>{};
    window.dovahhubGetPeopleStatus=raw=>window.dovahhubPeopleStatus({generation:JSON.parse(raw).generation,status:'Ready'});
    window.dovahhubWardrobeGet=()=>{};
    window.dovahhubPlayerOutfitsGet=()=>{};
    window.dovahhubSetWardrobe({outfits:[{id:11,name:'Companion outfit',items:[]}],assignments:{}});
    window.dovahhubSetCompanions({companions:[{id:'Test:companion',name:'Companion',refId:123,loaded:false,following:true}]});
    window.dovahhubSetPlayerOutfits({available:true,epoch:31,inventoryVersion:1,working:false,player:{name:'Cerberus',refId:20,loaded:false},inventory:[{token:0,name:'Steel Armor',worn:true}],presets:[{id:1,name:'Adventuring',pieces:[{name:'Steel Armor',token:0,available:true}]}]});
  });
  await setup(page);
  const tab=async(p,name)=>{const group=await p.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await p.locator('.wf-nav-group[data-group="'+group+'"]').click();const t=p.getByRole('tab',{name,exact:true});if(await t.getAttribute('aria-selected')!=='true')await t.click();};
  const rect=loc=>loc.evaluate(el=>{const r=el.getBoundingClientRect();return {x:r.x,y:r.y,width:r.width,height:r.height};});
  const sameRect=(a,b)=>Object.keys(a).every(k=>Math.abs(a[k]-b[k])<1);
  let baseline=null;
  const baselineCss={};
  try{
    for(const name of ['hearth-shell.css','nordic.css','themes.css']){
      const response=await page.request.get('http://127.0.0.1:5184/'+name,{timeout:2000});
      if(!response.ok())throw Error('Baseline unavailable');
      baselineCss[name]=await response.text();
    }
    baseline=await page.context().newPage();
  }catch{}
  if(baseline){
    try{
      await baseline.route('**/*',async route=>{
        const name=new URL(route.request().url()).pathname.split('/').pop();
        if(route.request().resourceType()==='document'){
          const response=await route.fetch();
          const body=(await response.text()).replace(/href="(hearth-shell|nordic|themes)\.css"/g,'href="$1.css?polish-baseline"');
          await route.fulfill({response,body});
        }else if(baselineCss[name]&&new URL(route.request().url()).search==='?polish-baseline')await route.fulfill({contentType:'text/css',body:baselineCss[name]});
        else await route.continue();
      });
      await baseline.setViewportSize({width:3440,height:1440});
      await baseline.goto(page.url());await setup(baseline);
      await baseline.evaluate(()=>document.fonts.ready);await page.evaluate(()=>document.fonts.ready);
      for(const name of ['People','Companions','Character','Wardrobe']){
        await tab(baseline,name);await tab(page,name);
        const selector={People:'#person-portrait-frame',Companions:'#companion-portrait-frame',Character:'#character-model-frame',Wardrobe:'#wardrobe-try-frame'}[name];
        check(sameRect(await rect(page.locator(selector)),await rect(baseline.locator(selector))),name+' preview rectangle unchanged');
      }
      await tab(baseline,'Relationships');await tab(page,'Relationships');
      const measure=async p=>p.locator('.wf-rel-grid').first().evaluate(el=>({card:el.firstElementChild.getBoundingClientRect().height,portrait:el.querySelector('.wf-rel-portrait').getBoundingClientRect().height,gap:el.nextElementSibling.getBoundingClientRect().top-el.getBoundingClientRect().bottom}));
      const before=await measure(baseline),after=await measure(page);
      check(Math.abs(before.portrait-after.portrait)<1&&Math.abs(before.card-after.card)<1,'relationship portraits and cards unchanged');
      check(after.gap<before.gap&&after.gap>20,'category gap reduced with breathing room');
      await tab(baseline,'Stats');await tab(page,'Stats');
      const sizes=async p=>p.locator('#stats-list .wf-stats-row').first().evaluate(el=>({height:el.getBoundingClientRect().height,font:getComputedStyle(el).fontSize,root:getComputedStyle(document.documentElement).fontSize}));
      const b=await sizes(baseline),a=await sizes(page);
      check(Math.abs(a.height-b.height)<1&&a.font===b.font&&a.root===b.root,'Stats density and responsive typography unchanged');
    }finally{await baseline.close();}
  }
  for(const theme of ['skyrim', 'skyrim-red', 'skyrim-pink', 'skyrim-green', 'skyrim-blue']){
    await page.evaluate(theme=>{document.documentElement.dataset.theme = theme;},theme);
    await tab(page,'Stats');
    check(await page.locator('#stats-list .wf-stats-row').first().evaluate(el=>getComputedStyle(el).cursor==='default'),theme+' Stats remains read-only');
    await page.locator('#stats-rail [data-category="Quest"]').click();
    check(await page.locator('#stats-title').textContent()==='Quests'&&await page.locator('#stats-list dd').textContent()==='123',theme+' Stats category behavior');
    await page.locator('#stats-rail [data-category="General"]').click();
    if(theme==='skyrim')await page.screenshot({path:'output/playwright/ui-polish-stats.png'});
    await tab(page,'Library');
    const book=page.locator('#library-list [data-meridian-id="book-20"]');
    check(await book.evaluate(el=>getComputedStyle(el).cursor==='pointer'),theme+' Library activation looks clickable');
    await book.click();
    check(await page.evaluate(()=>polishReads.at(-1).action==='read'&&polishReads.at(-1).formId==='20'),theme+' Library still opens exact book');
    if(theme==='skyrim')await page.screenshot({path:'output/playwright/ui-polish-library.png'});
    await tab(page,'Wardrobe');
    await page.locator('#wardrobe-mode-player').click();  // Your outfits: the player tries on (the Who list is for companions)
    // With no outfit open, the player's Wardrobe shows its situations panel (#player-outfit-auto); its empty state is
    // never drawn (player-outfits.js keeps it hidden).
    check(await page.locator('#player-outfit-auto').isVisible() && await page.locator('#player-outfit-fields').isHidden(),theme+' no outfit open: the situations panel shows');
    if(theme==='skyrim')await page.screenshot({path:'output/playwright/ui-polish-wardrobe.png'});
    await page.locator('#player-outfit-list').getByRole('button',{name:'Edit',exact:true}).click();
    check(await page.locator('#player-outfit-auto').isHidden()&&await page.locator('#player-outfit-fields').isVisible(),theme+' Edit opens the outfit editor in its place');
    await page.locator('#player-outfit-cancel').click();
    check(await page.locator('#player-outfit-auto').isVisible()&&await page.locator('#player-outfit-fields').isHidden(),theme+' Cancel brings the situations panel back');
    if(theme==='skyrim'){
      const edit=page.locator('#player-outfit-list').getByRole('button',{name:'Edit',exact:true});
      await edit.focus();await edit.press('Enter');
      check(await page.locator('#player-outfit-fields').isVisible(),'keyboard activation opens outfit editor');
      await page.locator('#player-outfit-cancel').click();await edit.focus();
      await page.evaluate(async()=>{
        const original=navigator.getGamepads;
        const pad={connected:true,buttons:Array.from({length:17},()=>({pressed:false,value:0})),axes:[0,0,0,0]};
        const frame=()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));
        Object.defineProperty(navigator,'getGamepads',{configurable:true,value:()=>[pad]});window.dovahhubInputPaused(false);
        try{await new Promise(r=>setTimeout(r,350));await frame();pad.buttons[0]={pressed:true,value:1};await frame();pad.buttons[0]={pressed:false,value:0};await frame();}
        finally{window.dovahhubInputPaused(true);Object.defineProperty(navigator,'getGamepads',{configurable:true,value:original});}
      });
      check(await page.locator('#player-outfit-fields').isVisible(),'controller A opens outfit editor through existing adapter');
      await page.locator('#player-outfit-cancel').click();
    }
    await tab(page,'Relationships');
    check(await page.locator('.wf-rel-card').count()===16,theme+' all categories retained');
    await page.locator('.wf-rel-card').first().hover();
    await page.locator('#relationship-filter-rail [data-filter="Wives"]').click();
    check(await page.locator('.wf-rel-card').count()===2,theme+' rank filter retained');
    await page.locator('#relationship-filter-rail [data-filter="all"]').click();
    for(const selector of ['.wf-rel-card','#relationship-filter-rail .hearth-filter-chip','.hearth-route-tab[data-route="relationships"]']){
      const control=page.locator(selector).first(),before=await rect(control);
      await control.evaluate(el=>{document.documentElement.dataset.meridianInput='gamepad';el.setAttribute('data-meridian-focused','');});
      check(await control.evaluate(el=>getComputedStyle(el).outlineStyle==='solid'&&parseFloat(getComputedStyle(el).outlineWidth)>=2),theme+' visible controller focus: '+selector);
      check(sameRect(before,await rect(control)),theme+' stable focused geometry: '+selector);
      await control.evaluate(el=>{el.removeAttribute('data-meridian-focused');document.documentElement.dataset.meridianInput='keyboardMouse';});
    }
    if(theme==='skyrim')await page.screenshot({path:'output/playwright/ui-polish-relationships.png'});
  }
  await page.evaluate(()=>window.dovahhubSetPeople({customRanks:['Wives'],people:[]}));
  check(await page.locator('.wf-rel-card').count()===0,'zero relationships uses existing empty state');
  await page.evaluate(()=>window.dovahhubSetPeople({customRanks:['Wives'],people:polishPeople.slice(0,1)}));
  check(await page.locator('.wf-rel-card').count()===1,'single relationship stable');
  await page.evaluate(()=>window.dovahhubSetPeople({customRanks:['Wives'],people:Array.from({length:40},(_,i)=>({...polishPeople[0],id:'Many:'+i,name:'Person '+i}))}));
  check(await page.locator('.wf-rel-card').count()===40,'many relationships remain in one gallery scroll');
  check(await page.locator('.wf-rel-gallery').evaluate(el=>el.scrollHeight>el.clientHeight&&getComputedStyle(el.querySelector('.wf-rel-grid')).overflowY==='visible'),'long categories use existing gallery scroll only');
  check(errors.length===0,'no page errors');
  return checks;
}
