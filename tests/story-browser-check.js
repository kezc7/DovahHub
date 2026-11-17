// Simulated bridge replies only; native dispatch isn't exercised.
async page => {
  // The tab bar shows one group at a time: open the tab's group first, as a player does.
  const openTab=async name=>{const group=await page.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await page.locator('.wf-nav-group[data-group="'+group+'"]').click();const tab=page.getByRole('tab',{name,exact:true});if(await tab.getAttribute('aria-selected')!=='true')await tab.click();};
  await page.reload();
  const checks=[], errors=[];
  page.on('pageerror', e=>errors.push(e.message));
  const check=(value,name)=>{if(!value)throw Error(name);checks.push(name);};
  await page.setViewportSize({width:3440,height:1440});
  await page.evaluate(()=>{
    window.storyCalls=[]; window.storyActions=[];
    window.dovahhubGetStory=raw=>storyCalls.push(JSON.parse(raw));
    window.dovahhubStoryAction=raw=>{const action=JSON.parse(raw);storyActions.push(action);storyCalls.push(action);};
    window.dovahhubSetModules(['story']);
    window.storyFixture={available:true,epoch:1,revision:0,options:{enabled:false,detailed:false,notifications:false,chapters:true,dates:true,categories:15,perspective:'first'},
      character:{name:'Ada',race:'Breton',level:25,location:'A Mod Town',playtime:null,factions:['A Mod Guild']},rows:[],chapterList:[],latest:[],related:[],counts:{},totalEvents:0,page:0,pages:1,total:0,chapter:0};
  });
  const reply=async(extra={})=>page.evaluate(extra=>window.dovahhubSetStory({...storyFixture,generation:storyCalls.at(-1).generation,...extra}),extra);
  const section=name=>page.locator('[data-story-view="'+name+'"]');
  const reading=page.locator('#story-content');
  await openTab('Your Story');
  check(await page.locator('#story-enabled').isDisabled(),'loading locks settings');
  await reply();
  check((await reading.textContent()).includes('Earlier adventures will not be reconstructed'),'empty state says earlier adventures are not reconstructed');
  check(!(await page.locator('#story-enabled').isChecked()),'a story turned off shows as off');
  check((await reading.textContent()).includes('Current memberships only'),'factions not presented as history');
  await reading.getByRole('button',{name:'Begin recording',exact:true}).click();
  check(await page.evaluate(()=>storyActions.at(-1).options.enabled===true && storyActions.at(-1).epoch===1),'explicit enable uses save epoch');
  await reading.getByRole('button',{name:'Begin recording',exact:true}).click();
  check(await page.evaluate(()=>storyActions.length===1),'pending duplicate action ignored');
  await page.evaluate(()=>{
    storyFixture.options.enabled=true; storyFixture.totalEvents=130;storyFixture.counts={'quest-complete':2,dragon:1,discovery:4};
    storyFixture.chapterList=[{id:1,title:'A record begins',date:'Morndas',count:24},{id:2,title:'The path of a Mod Quest',date:'Tirdas',count:106}];
    window.storyRows=Array.from({length:130},(_,i)=>({id:i+1,kind:i%2?'quest-complete':'level',date:'Morndas '+i,location:'A Mod Town',text:'I recorded event '+(i+1)+'.'}));
    storyFixture.latest=storyRows.slice(-5);
  });
  await reply();
  check(await reading.locator('article').count()===5,'overview latest five records');
  await reading.getByRole('button',{name:'Continue reading',exact:true}).click();
  check(await page.evaluate(()=>storyCalls.at(-1).view==='chapters' && storyCalls.at(-1).chapter===0),'continue requests newest chapter');
  await reply({chapter:2,rows:[{id:25,kind:'quest-start',date:'Tirdas',location:'A Mod Town',text:'I began the quest "A Mod Quest".'}]});
  check(await page.locator('#story-chapter').inputValue()==='2','chapter selection reflects native choice');
  await page.locator('#story-chapter-prev').click();
  check(await page.evaluate(()=>storyCalls.at(-1).chapter===1),'previous chapter request');
  await reply({chapter:1,rows:[{id:1,kind:'begin',date:'Morndas',text:'My record begins here as Ada.'}]});
  check(await page.locator('#story-chapter-prev').isDisabled(),'first chapter has no previous');
  await page.locator('#story-chapter').selectOption('2');
  check(await page.evaluate(()=>storyCalls.at(-1).chapter===2),'dropdown chapter navigation');
  await reply({chapter:2});
  await section('timeline').focus();await section('timeline').press('Enter');
  check(await page.evaluate(()=>storyCalls.at(-1).view==='timeline'),'keyboard section activation');
  await reply({rows:await page.evaluate(()=>storyRows.slice(0,64)),total:130,pages:3});
  check(await reading.locator('article').count()===64,'bounded timeline page');
  check(await page.locator('#story-prev').isDisabled() && await page.locator('#story-next').isEnabled(),'first page controls');
  await page.locator('#story-next').click();
  check(await page.evaluate(()=>storyCalls.at(-1).page===1),'next page request');
  await reply({rows:await page.evaluate(()=>storyRows.slice(64,128)),page:1,total:130,pages:3});
  check(await page.locator('#story-page').textContent()==='Page 2 of 3','pagination label');
  await page.locator('#story-search').fill('A Mod Quest');
  const before=await page.evaluate(()=>storyCalls.length);
  check(await page.evaluate(()=>storyCalls.length)===before,'typing does not poll native');
  await page.locator('#story-search').press('Enter');
  check(await page.evaluate(()=>storyCalls.at(-1).search==='A Mod Quest' && storyCalls.at(-1).page===0),'explicit search resets page');
  await reply({rows:[],pages:1,total:0});
  check((await reading.textContent()).includes('No records match'),'empty filtered result');
  await page.locator('#story-category').selectOption('2');
  check(await page.evaluate(()=>storyCalls.at(-1).category===2),'timeline category uses native evidence filter');await reply();
  await section('people').click();
  await reply({rows:[{key:'Mod.esp|0x800',name:'<img src=x onerror=alert(1)>',count:1,context:'I killed this person.',race:'Nord',affiliation:'Guild',firstDate:'Tirdas'}]});
  check(await reading.locator('img,script').count()===0 && (await reading.textContent()).includes('<img'),'names rendered as text');
  await reading.getByRole('button').click();
  check(await page.evaluate(()=>storyCalls.at(-1).entity==='Mod.esp|0x800'),'people exact stable identity');
  await reply({rows:[{key:'Mod.esp|0x800',name:'Named NPC',count:1,context:'I killed this person.',race:'Nord',affiliation:'Guild',firstDate:'Tirdas'}],related:[{id:7,kind:'named-death',text:'I killed Named NPC.'}]});
  check((await reading.textContent()).includes('I killed this person.') && !(await reading.textContent()).includes('current status not inferred'),'natural evidence-based death context');
  await section('places').click();await reply({rows:[{key:'discovery:10',name:'A Ruin',count:1,context:'Map discovery label; marker identity unavailable',region:''}]});
  await reading.getByRole('button').click();
  check(await page.evaluate(()=>storyCalls.at(-1).entity==='discovery:10'),'unknown marker identity preserved separately');await reply();
  // Each option applies as it changes; hidden ones keep their defaults.
  await page.locator('#story-perspective').selectOption('chronicle');
  check(await page.evaluate(()=>{const o=storyActions.at(-1).options;return o.perspective==='chronicle'&&o.categories===15&&o.chapters===true;}),'narration applies at once');await reply();
  await page.locator('#story-dates').uncheck();
  check(await page.evaluate(()=>storyActions.at(-1).options.dates===false),'dates apply at once');
  await page.evaluate(()=>storyFixture.options=storyActions.at(-1).options);await reply();
  await page.locator('#story-export-markdown').click();
  check(await page.evaluate(()=>storyActions.at(-1).op==='book'),'Markdown export first asks for the whole book');await page.evaluate(()=>window.dovahhubStoryBook({name:'Ada',dates:false,chapters:[{id:1,title:'First steps',entries:[{text:'Found a *strange* stone'}]}]}));await reply();check(await page.evaluate(()=>{const a=storyActions.at(-1);return a.op==='export'&&a.format==='markdown'&&!('path' in a)&&a.text.includes('Found a \\*strange\\* stone')&&a.text.includes('## Chapter 1');}),'then sends the Markdown it wrote, escaped, with no client path');await reply({message:'Exported to SKSE/DovahHub/Stories/test.md'});
  check((await page.locator('#story-status').textContent()).includes('Exported to'),'export path feedback');
  await page.locator('#story-export-json').click();check(await page.evaluate(()=>storyActions.at(-1).format==='json'),'JSON export');await reply();
  await section('overview').focus();
  await page.evaluate(async()=>{
    const original=navigator.getGamepads,pad={connected:true,buttons:Array.from({length:17},()=>({pressed:false,value:0})),axes:[0,0,0,0]};
    const frame=()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));
    Object.defineProperty(navigator,'getGamepads',{configurable:true,value:()=>[pad]});window.dovahhubInputPaused(false);
    try{await new Promise(r=>setTimeout(r,350));await frame();pad.buttons[0]={pressed:true,value:1};await frame();pad.buttons[0]={pressed:false,value:0};await frame();}
    finally{window.dovahhubInputPaused(true);Object.defineProperty(navigator,'getGamepads',{configurable:true,value:original});}
  });
  check(await page.evaluate(()=>storyCalls.at(-1).view==='overview'),'controller A uses existing adapter');await reply();
  for(const size of [{width:3440,height:1440},{width:1920,height:1080}]) {
    await page.setViewportSize(size);
    for(const theme of ['skyrim', 'skyrim-red', 'skyrim-pink', 'skyrim-green', 'skyrim-blue']) {
      await page.evaluate(theme=>{document.documentElement.dataset.theme = theme;},theme);
      const control=section('timeline'),beforeBox=await control.boundingBox();
      await control.evaluate(el=>{document.documentElement.dataset.meridianInput='gamepad';el.setAttribute('data-meridian-focused','');});
      check(await control.evaluate(el=>getComputedStyle(el).outlineStyle==='solid'&&parseFloat(getComputedStyle(el).outlineWidth)>=2),theme+' '+size.width+' controller focus');
      check(JSON.stringify(await control.boundingBox())===JSON.stringify(beforeBox),theme+' '+size.width+' focus no shift');
      check(await page.locator('.wf-story-workspace').evaluate(el=>el.scrollWidth<=el.clientWidth+1),theme+' '+size.width+' no workspace horizontal overflow');
      await control.evaluate(el=>{el.removeAttribute('data-meridian-focused');document.documentElement.dataset.meridianInput='keyboardMouse';});
      await page.locator('.wf-story-options').evaluate(el=>el.scrollTop=0);
      await reading.evaluate(el=>el.scrollTop=0);
      if(theme==='skyrim'||size.width===3440)await page.screenshot({path:'output/playwright/story-'+theme+'-'+size.width+'.png'});
    }
  }
  await page.locator('#story-refresh').click();const old=await page.evaluate(()=>storyCalls.at(-1).generation);
  await page.evaluate(old=>window.dovahhubSetStory({...storyFixture,generation:old-1,character:{name:'STALE'}}),old);
  check(await page.locator('#story-title').textContent()!=='STALE','old generation rejected');
  await reply({epoch:2,character:{name:'OTHER SAVE'}});
  check(await page.evaluate(()=>storyCalls.at(-1).epoch===2&&storyCalls.at(-1).view==='overview'),'new save boundary resets navigation and requeries');
  await reply({epoch:2,totalEvents:0,chapterList:[],latest:[],character:{name:'OTHER SAVE'},options:{enabled:false,categories:15,chapters:true,dates:true,perspective:'first'}});
  check(await reading.locator('article').count()===0 && await page.locator('.wf-story-cover-name').textContent()==='OTHER SAVE','other save no old record DOM');
  await page.locator('#story-refresh').click();const hiddenGeneration=await page.evaluate(()=>storyCalls.at(-1).generation);
  await openTab('Stats');
  await page.evaluate(g=>window.dovahhubSetStory({...storyFixture,generation:g,character:{name:'HIDDEN'}}),hiddenGeneration);
  check(await reading.locator('article').count()===0,'late hidden reply ignored');
  await openTab('Your Story');await reply({available:false,epoch:2});
  check(await page.locator('#story-enabled').isDisabled() && (await reading.textContent()).includes('Load a save'),'unavailable honest disabled fallback');
  await page.evaluate(()=>window.dovahhubSetModules([]));check(await page.getByRole('tab',{name:'Your Story',exact:true}).isHidden(),'absent optional module hidden');
  check(errors.length===0,'no browser script exceptions');
  return {passed:checks.length,checks};
}
