// Simulates native close/open notifications only; does not execute BookMenu.
async page=>{
  // The tab bar shows one group at a time: open the tab's group first, as a player does.
  const openTab=async name=>{const group=await page.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await page.locator('.wf-nav-group[data-group="'+group+'"]').click();const tab=page.getByRole('tab',{name,exact:true});if(await tab.getAttribute('aria-selected')!=='true')await tab.click();};
  const checks=[];const check=(ok,name)=>{if(!ok)throw Error(name);checks.push(name);};
  await page.evaluate(()=>{
    window.libraryReturnCalls=[];
    window.librarySavedViews=[];
    window.dovahhubSaveViewState=raw=>librarySavedViews.push(JSON.parse(raw));
    window.dovahhubLibraryAction=raw=>libraryReturnCalls.push(JSON.parse(raw));
    window.dovahhubSetModules([]);
    window.libraryReturnBooks={books:[{formId:'10',name:'Field Journal',category:'Journals',source:'Test.esp'},
      {formId:'20',name:'Mountain Journal',category:'Journals',source:'Test.esp'},
      {formId:'30',name:'A Note',category:'Notes',source:'Test.esp'}]};
    window.dovahhubSetLibrary(libraryReturnBooks);
  });
  await openTab('Library');
  await page.locator('#library-rail [data-category="Journals"]').click();
  await page.locator('#library-search').fill('Mountain');
  check(await page.evaluate(()=>libraryReturnCalls.every(c=>c.action!=='read')),'render, shelf and search do not read');
  const before=await page.locator('#library-detail-name').textContent();
  await page.locator('#library-list [data-meridian-id="book-20"] .hearth-row-name span').click();
  check(await page.evaluate(()=>libraryReturnCalls.at(-1).action==='read'&&libraryReturnCalls.at(-1).formId==='20'),'clicking journal name reads exact journal');
  check(await page.evaluate(()=>librarySavedViews.at(-1).route==='library'&&librarySavedViews.at(-1).library==='20'),'row activation saves Library route and exact selection');
  await page.evaluate(()=>{window.dovahhubClosed();window.dovahhubOpening('');window.dovahhubSetLibrary(libraryReturnBooks);});
  check(await page.getByRole('tab',{name:'Library',exact:true}).getAttribute('aria-selected')==='true','reopen retains Library route');
  check(await page.locator('#library-search').inputValue()==='Mountain','reopen retains search');
  check(await page.locator('#library-rail [data-category="Journals"]').evaluate(n=>n.classList.contains('is-selected')),'reopen retains shelf');
  check(await page.locator('#library-detail-name').textContent()===before,'reopen retains selected journal');
  check(await page.evaluate(()=>libraryReturnCalls.filter(c=>c.action==='read').length)===1,'return and snapshot refresh do not reopen book');
  await page.locator('#library-read').click();
  check(await page.evaluate(()=>libraryReturnCalls.filter(c=>c.action==='read').length)===2,'Read remains usable after return');
  await page.locator('#library-search').fill('');
  const journal=page.locator('#library-list [data-meridian-id="book-10"]');
  await journal.focus();
  check(await page.evaluate(()=>libraryReturnCalls.filter(c=>c.action==='read').length)===2,'focus alone does not read');
  await journal.press('Enter');
  check(await page.evaluate(()=>libraryReturnCalls.at(-1).formId==='10'&&libraryReturnCalls.filter(c=>c.action==='read').length===3),'Enter reads newly activated journal once');
  await journal.press('Space');
  check(await page.evaluate(()=>libraryReturnCalls.filter(c=>c.action==='read').length)===4,'Space reads once');
  await journal.dispatchEvent('keydown',{key:'Enter',repeat:true});
  check(await page.evaluate(()=>libraryReturnCalls.filter(c=>c.action==='read').length)===4,'held keyboard activation does not repeat');
  await page.locator('#library-rail [data-category="Notes"]').click();
  const note=page.locator('#library-list [data-meridian-id="book-30"]');
  await note.click();
  check(await page.evaluate(()=>libraryReturnCalls.at(-1).formId==='30'&&libraryReturnCalls.filter(c=>c.action==='read').length===5),'note row reads exact note once');
  // Use the actual controller adapter with a simulated standard gamepad.
  await page.evaluate(async()=>{
    window.libraryPad={connected:true,buttons:Array.from({length:17},()=>({pressed:false,value:0})),axes:[0,0,0,0]};
    Object.defineProperty(navigator,'getGamepads',{configurable:true,value:()=>[libraryPad]});
    window.dovahhubInputPaused(false);
    await new Promise(resolve=>setTimeout(resolve,350));  // past the controller's 300 ms settle after resuming
    await new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));
  });
  await note.focus();
  check(await page.evaluate(()=>libraryReturnCalls.filter(c=>c.action==='read').length)===5,'controller highlight does not read');
  await page.evaluate(async()=>{
    libraryPad.buttons[0]={pressed:true,value:1};
    await new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));
    libraryPad.buttons[0]={pressed:false,value:0};
    await new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve)));
  });
  check(await page.evaluate(()=>libraryReturnCalls.at(-1).formId==='30'&&libraryReturnCalls.filter(c=>c.action==='read').length===6),'controller A reads highlighted note once');
  await page.locator('#library-search').fill('missing title');
  check(await page.locator('#library-read').isDisabled(),'empty result disables Read');
  check(await page.evaluate(()=>libraryReturnCalls.filter(c=>c.action==='read').length)===6,'empty filter does not read');
  await page.locator('#library-search').fill('');
  await page.evaluate(()=>{delete window.dovahhubLibraryAction;});
  await page.locator('#library-list [data-meridian-id="book-30"]').click();
  check(await page.locator('#library-detail-name').textContent()==='A Note','selection remains safe without native bridge');
  await page.evaluate(()=>{window.dovahhubInputPaused(true);delete window.libraryPad;});
  return checks;
}
