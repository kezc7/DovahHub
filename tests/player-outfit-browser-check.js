// setup: player-outfit-browser-setup.js; tab wardrobe
async page => {
  const checks=[];
  const check=(value,name)=>{if(!value)throw new Error(name);checks.push(name);};
  const row=name=>page.locator('#player-outfit-list .wf-wardrobe-row').filter({has:page.locator('b',{hasText:name})});
  await page.locator('#wardrobe-mode-player').click();  // Your outfits (the Wardrobe opens on Companions)
  check(await page.locator('#player-outfit-library').isVisible(),'player owns a separate preset library');
  check(!await page.locator('#wardrobe-list').isVisible() && !await page.locator('#wardrobe-preview').isVisible(),'NPC outfit list/try-on hidden for player');
  check((await page.locator('#wardrobe-try-note').textContent()).includes('not undone'),'persistent equipment action is explicit');
  check(await page.evaluate(()=>playerOutfitCalls.previews.some(x=>x.refId===20 && x.mode==='body')),'player full-body preview uses actual player reference');
  check(await row('Stored at home').getByRole('button',{name:'Equip',exact:true}).isDisabled(),'missing item disables equip');
  await page.locator('#player-outfit-capture-name').fill('Travel');
  await page.locator('#player-outfit-capture').click();
  check(await page.evaluate(()=>playerOutfitCalls.changes.at(-1).action)==='capture','capture requests actual worn items, not all armor records');
  check(await row('Travel').count()===1,'captured outfit appears');
  await page.locator('#player-outfit-new').click();
  await page.locator('#player-outfit-name').fill('<img src=x onerror=alert(1)>');
  await page.locator('#player-outfit-search').fill('Legendary');
  await page.locator('#player-outfit-inventory input').check();
  await page.locator('#player-outfit-save').click();
  const saved=await page.evaluate(()=>playerOutfitCalls.changes.at(-1));
  check(saved.action==='save' && saved.tokens.length===1 && saved.tokens[0]===1 && saved.epoch===31 && saved.inventoryVersion>0,'editor saves exact snapshot token with epoch/version');
  check(await page.locator('#player-outfit-list img').count()===0 && (await page.locator('#player-outfit-list').textContent()).includes('<img src=x'),'preset names remain literal text');
  await row('<img src=x').getByRole('button',{name:'Equip',exact:true}).click();
  check(await page.evaluate(()=>playerOutfitCalls.changes.at(-1).action)==='equip','manual Equip uses player bridge');
  check(await page.evaluate(()=>playerOutfitFixture.inventory[1].worn && !playerOutfitFixture.inventory[0].worn),'simulated equipment result refreshes player inventory');
  await row('Stored at home').getByRole('button',{name:'Edit',exact:true}).click();
  check(await page.locator('#player-outfit-save').isDisabled(),'editing missing pieces does not silently discard them');
  await page.locator('#player-outfit-drop-missing').click();
  await page.locator('#player-outfit-use-worn').click();
  check(await page.locator('#player-outfit-save').isEnabled(),'explicitly replace missing pieces with worn selection');
  await page.locator('#player-outfit-save').click();
  const before=await page.evaluate(()=>playerOutfitCalls.changes.length);
  await row('Travel').getByRole('button',{name:'Delete',exact:true}).click();
  check(await page.evaluate(()=>playerOutfitCalls.changes.length)===before,'delete requires confirmation');
  await row('Travel').getByRole('button',{name:'Sure?',exact:true}).click();
  check(await row('Travel').count()===0,'confirmed delete removes metadata');
  await page.locator('#player-outfit-new').click();
  check(await page.locator('#player-outfit-inventory label').filter({hasText:'Temporary scripted'}).locator('input').isDisabled(),'temporary scripted gear cannot be selected');
  await page.locator('#player-outfit-name').fill('Rejected draft');
  await page.locator('#player-outfit-use-worn').click();
  await page.evaluate(()=>{window.playerOutfitReject=true;});
  await page.locator('#player-outfit-save').click();
  check(await page.locator('#player-outfit-name').inputValue()==='Rejected draft' && await page.locator('#player-outfit-save').isEnabled(),'failed request preserves draft and releases pending controls');
  await page.evaluate(()=>{window.playerOutfitReject=false;playerOutfitFixture.inventoryVersion++;sendPlayerOutfitFixture();});
  check(!await page.locator('#player-outfit-fields').isVisible(),'new inventory version invalidates draft tokens');
  await page.evaluate(()=>{playerOutfitFixture.epoch++;sendPlayerOutfitFixture();window.dovahhubPlayerOutfitResult({epoch:31,ok:false,message:'STALE'});});
  check(!(await page.locator('#player-outfit-status').textContent()).includes('STALE'),'old-save result ignored');
  await page.evaluate(()=>{playerOutfitFixture.available=false;sendPlayerOutfitFixture();});
  check(await page.locator('#player-outfit-new').isDisabled() && await page.locator('#player-outfit-capture').isDisabled(),'combat/busy/no-save disables mutations');
  await page.evaluate(()=>{playerOutfitFixture.available=true;sendPlayerOutfitFixture();});
  await page.locator('#wardrobe-mode-companions').click();  // Companions, then who
  await page.locator('#wardrobe-try-who').selectOption('Test.esp:123');
  check(await page.locator('#wardrobe-list').isVisible() && !await page.locator('#player-outfit-library').isVisible(),'companion wardrobe remains available');
  await page.locator('#wardrobe-new').click();
  check(await page.locator('#wardrobe-preview').isEnabled(),'companion try-on remains functional');
  await page.locator('#wardrobe-mode-player').click();  // Your outfits: the player tries on (the Who list is for companions)
  check(await page.evaluate(()=>playerOutfitCalls.npc.length)===0,'player never invokes companion dressing or cancellation');
  for(const [width,height] of [[3440,1440],[1920,1080]]) {
    await page.setViewportSize({width,height});
    await page.locator('#player-outfit-new').click();
    await page.locator('#player-outfit-name').fill('Cerberus — Adventuring');
    await page.locator('#player-outfit-use-worn').click();
    const overflow=await page.evaluate(()=>Array.from(document.querySelectorAll('.hearth-workspace--wardrobe > *')).map(el=>el.scrollWidth-el.clientWidth));
    check(overflow.every(x=>x<=1),'no horizontal panel overflow at '+width+'x'+height);
    await page.screenshot({path:'output/playwright/player-outfits-'+width+'.png'});
  }
  await page.evaluate(()=>{
    playerOutfitFixture.inventory=Array.from({length:170},(_,i)=>({token:i,name:'Armor '+i,worn:false}));
    playerOutfitFixture.inventoryVersion++;sendPlayerOutfitFixture();
  });
  await page.locator('#player-outfit-new').click();
  check(await page.locator('#player-outfit-inventory input').count()===150,'large inventories have bounded rendering');
  await page.locator('#player-outfit-search').fill('Armor 169');
  check(await page.locator('#player-outfit-inventory input').count()===1,'search reaches items beyond first 150');
  return checks;
}
