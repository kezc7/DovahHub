// Simulated People data; no Skyrim reads or gameplay changes are executed.
async page => {
  // The tab bar shows one group at a time: open the tab's group first, as a player does.
  const openTab=async name=>{const group=await page.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await page.locator('.wf-nav-group[data-group="'+group+'"]').click();const tab=page.getByRole('tab',{name,exact:true});if(await tab.getAttribute('aria-selected')!=='true')await tab.click();};
  const checks=[];
  const check=(ok,name)=>{if(!ok)throw Error(name);checks.push(name);};
  const names=()=>page.locator('#relationship-body .wf-rel-card b').allTextContents();
  const expectNames=async(expected,name)=>check(JSON.stringify(await names())===JSON.stringify(expected),name);
  const rank=key=>page.locator('#relationship-filter-rail [data-filter="'+key+'"]');
  const count=key=>page.locator('#relationship-filter-rail [data-count-for="'+key+'"]').textContent();
  const gender=page.getByLabel('Gender',{exact:true});
  await page.evaluate(()=>{
    window.relationshipGenderWrites=[];
    window.dovahhubSetPersonPrefs=raw=>relationshipGenderWrites.push(raw);
    window.dovahhubSetModules([]);
    document.documentElement.dataset.theme='skyrim-pink';
    window.genderFixture={customRanks:['Wives','Friends (Guild)'],people:[
      {id:'Test:1',name:'Ada',female:true,relationship:'Friend'},
      {id:'Test:2',name:'Bryn',female:false,relationship:'Friend'},
      {id:'Test:3',name:'Clara',female:true,relationship:'Lover'},
      {id:'Test:4',name:'Darin',female:false,relationship:'Lover'},
      {id:'Test:5',name:'Elin',female:true,relationship:'Wives',relationshipAuto:'Ally'},
      {id:'Test:6',name:'Farin',female:false,relationship:'Friends (Guild)',relationshipAuto:'Friend'},
      {id:'Test:7',name:'Garin',female:false,relationship:'Acquaintance',encounters:2},
      {id:'Test:8',name:'Hidden woman',female:true,relationship:'Friend',excluded:true},
      {id:'Test:9',name:'Summoned man',female:false,relationship:'Friend',summon:true},
      {id:'Test:10',name:'Stranger',female:true,relationship:'Acquaintance'}
    ]};
    window.dovahhubSetPeople(genderFixture);
  });
  await openTab('Relationships');
  check(await gender.inputValue()==='all','gender defaults to All');
  check((await names()).length===7,'All retains existing close-person exclusions');
  await gender.selectOption('female');
  check((await names()).slice().sort().join(',')==='Ada,Clara,Elin','Female shows only women');
  check(await count('all')==='3' && await count('Friend')==='1','rank counts follow gender');
  await rank('Lover').click();
  await expectNames(['Clara'],'Female combines with Lovers');
  await gender.selectOption('male');
  await expectNames(['Darin'],'Male combines with Lovers; an encounter makes nobody a Lover (DHUB-127)');
  check(await page.locator('#relationship-body .wf-rel-profile .wf-rel-name').textContent()==='Darin','hidden female selection replaced with a visible male');
  await rank('Wives').click();
  check(await page.getByText('No one in this view',{exact:true}).isVisible(),'empty gender/rank combination shows filter empty state');
  check(await rank('Wives').evaluate(el=>el.classList.contains('is-selected')),'empty combination preserves chosen custom rank');
  await gender.selectOption('female');
  await expectNames(['Elin'],'custom rank restored when gender matches');
  await rank('all').click();
  await page.locator('#relationship-search').fill('  aDA  ');
  await expectNames(['Ada'],'gender combines with case-insensitive trimmed search');
  check(await count('all')==='3','search does not change gender-scoped rank counts');
  await gender.selectOption('male');
  check(await page.getByText('No one in this view',{exact:true}).isVisible(),'search and opposing gender correctly empty');
  await page.locator('#relationship-search').fill('');
  check((await names()).slice().sort().join(',')==='Bryn,Darin,Farin,Garin','Male keeps all eligible male ranks');
  await rank('Friends (Guild)').click();
  await expectNames(['Farin'],'custom rank with parentheses filters normally');
  await page.evaluate(()=>window.dovahhubSetPeople(genderFixture));
  await expectNames(['Farin'],'snapshot refresh retains combined filters');
  await rank('all').click();
  await gender.selectOption('all');
  check((await names()).length===7 && await count('all')==='7','All restores both genders and counts');
  await gender.focus();
  await gender.press('ArrowDown');
  check(await gender.inputValue()==='all' && (await names()).length===7,'an arrow key on the closed dropdown changes nothing (DHUB-134)');
  await gender.press('Enter');
  await page.keyboard.press('ArrowDown');
  await page.keyboard.press('Enter');
  check(await gender.inputValue()==='male' && (await names()).length===4,'Enter opens its list; Down, Enter chooses Male');
  await gender.selectOption('all');
  await gender.focus();
  await page.evaluate(async()=>{
    const original=navigator.getGamepads;
    const pad={connected:true,buttons:Array.from({length:17},()=>({pressed:false,value:0})),axes:[0,0,0,0]};
    const frame=()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));
    const press=async index=>{pad.buttons[index]={pressed:true,value:1};await frame();pad.buttons[index]={pressed:false,value:0};await frame();};
    Object.defineProperty(navigator,'getGamepads',{configurable:true,value:()=>[pad]});
    window.dovahhubInputPaused(false);
    try{await new Promise(r=>setTimeout(r,350));await frame();await press(0);await press(13);await press(0);}  // past the controller's 300 ms settle after resuming
    finally{window.dovahhubInputPaused(true);Object.defineProperty(navigator,'getGamepads',{configurable:true,value:original});}
  });
  check(await gender.inputValue()==='male' && (await names()).length===4,'controller A opens the list, D-pad down, A chooses Male (DHUB-134): '+(await gender.inputValue())+' '+(await names()).length);
  await gender.selectOption('all');
  for(const [width,height] of [[3440,1440],[1920,1080]]){
    await page.setViewportSize({width,height});
    await page.evaluate(()=>document.fonts.ready);
    const fits=await page.locator('#relationships-root .wf-rel-toolbar').evaluate(toolbar=>{
      const box=toolbar.getBoundingClientRect();
      return toolbar.scrollWidth<=toolbar.clientWidth+1 && Array.from(toolbar.children).every(el=>{
        const r=el.getBoundingClientRect();return r.left>=box.left && r.right<=box.right+1 && r.top>=box.top && r.bottom<=box.bottom+1;
      });
    });
    check(fits,'toolbar controls fit at '+width);
    await page.screenshot({path:'output/playwright/relationship-gender-'+width+'.png'});
  }
  check(await page.evaluate(()=>relationshipGenderWrites.length)===0,'filtering sends no person-preference/gameplay writes');
  return checks;
}
