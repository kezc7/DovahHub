// setup: player-outfit-browser-setup.js; tab wardrobe
// Run after player-outfit-browser-setup. Simulated renderer only.
async page=>{
  // The tab bar shows one group at a time: open the tab's group first, as a player does.
  const openTab=async name=>{const group=await page.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await page.locator('.wf-nav-group[data-group="'+group+'"]').click();const tab=page.getByRole('tab',{name,exact:true});if(await tab.getAttribute('aria-selected')!=='true')await tab.click();};
  const checks=[],check=(ok,label)=>{if(!ok)throw Error(label);checks.push(label);};
  await page.setViewportSize({width:3440,height:1440});
  await page.evaluate(()=>{
    window.previewRace={items:[],rects:[],requests:[]};
    window.dovahhubSetModules(['inventory']);
    window.dovahhubSetSettings({nativeItem3D:true,modules:['inventory']});
    window.dovahhubLoadPreviewModel=raw=>previewRace.items.push(JSON.parse(raw));
    window.dovahhubSetPeopleRect=raw=>previewRace.rects.push(JSON.parse(raw));
    window.dovahhubGetPeopleStatus=raw=>previewRace.requests.push(JSON.parse(raw));
    window.previewNote={name:'Formula of Corpse Healing',formId:'999',modelPath:'Clutter/Books/Note01/Note02.nif',category:'Books',count:1};
  });
  await openTab('Wardrobe');
  await page.locator('#wardrobe-mode-player').click();  // Your outfits: the player tries on (the Who list is for companions)
  await page.waitForFunction(()=>previewRace.requests.length>0);
  const first=await page.evaluate(()=>previewRace.requests.at(-1).generation);
  const covered=()=>page.evaluate(()=>document.getElementById('wardrobe-try-frame').classList.contains('is-loading')&&
    !document.getElementById('wardrobe-try-placeholder').hidden&&document.querySelector('.hearth-shell').style.getPropertyValue('--hole-w')==='0px');
  check(await covered(),'Wardrobe keeps loading carrier covered');
  check(await page.evaluate(()=>previewRace.rects.some(r=>r.visible)),'native receives visible placement while page covers loading');
  await page.evaluate(()=>window.dovahhubSetInventory([previewNote]));
  check(await page.evaluate(()=>previewRace.items.length)===0,'background inventory snapshot cannot load note into Wardrobe');
  await page.evaluate(generation=>window.dovahhubPeopleStatus({generation,status:'Ready'}),first);
  check(await page.locator('#wardrobe-try-placeholder').isHidden(),'Ready hides loading cover');
  check(await page.evaluate(()=>parseFloat(document.querySelector('.hearth-shell').style.getPropertyValue('--hole-w'))>0),'Ready reveals player frame');
  await page.locator('#player-outfit-capture-name').fill('Travel');await page.locator('#player-outfit-capture').click();
  await page.evaluate(()=>window.dovahhubSetInventory([{...previewNote,count:2}]));
  check(await covered(),'saving/reloading player outfit covers new carrier');
  check(await page.evaluate(()=>previewRace.items.length)===0,'post-save inventory refresh cannot evict player');
  await page.waitForFunction(first=>previewRace.requests.at(-1).generation!==first,first);
  const second=await page.evaluate(()=>previewRace.requests.at(-1).generation);
  await page.evaluate(generation=>window.dovahhubPeopleStatus({generation,status:'Ready'}),first);
  check(await covered(),'stale Ready cannot uncover replacement player load');
  await page.evaluate(generation=>window.dovahhubPeopleStatus({generation,status:'Ready'}),second);
  check(await page.locator('#wardrobe-try-placeholder').isHidden(),'replacement Ready reveals model');
  await openTab('Inventory');
  check(await page.evaluate(()=>previewRace.items.at(-1).formId)==='999','returning to Inventory loads its actual current selection');
  await openTab('Wardrobe');
  await page.waitForFunction(second=>previewRace.requests.at(-1).generation!==second,second);
  const third=await page.evaluate(()=>previewRace.requests.at(-1).generation);
  await page.evaluate(generation=>window.dovahhubPeopleStatus({generation,status:'Failed'}),third);
  check(await page.locator('#wardrobe-try-frame').evaluate(n=>!n.classList.contains('is-live')&&!n.classList.contains('is-loading')),'failure clears loading/live state');
  check(await page.locator('#wardrobe-try-placeholder').isVisible(),'failure remains an honest placeholder');
  check(await page.evaluate(()=>document.querySelector('.hearth-shell').style.getPropertyValue('--hole-w'))==='0px','failure closes native hole');
  return checks;
}
