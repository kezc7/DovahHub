// CLI fixture: simulated bridge/equipment only, not Skyrim runtime validation.
async page => {
  await page.evaluate(() => {
    window.playerOutfitCalls = { changes: [], previews: [], npc: [], refreshes: 0 };
    window.playerOutfitFixture = { available: true, epoch: 31, inventoryVersion: 1, working: false,
      player: { name: 'Cerberus', refId: 20, loaded: true },
      inventory: [{token:0,name:'Steel Armor',worn:true},{token:1,name:'Steel Armor (Legendary) — custom enchantment',worn:false},
        {token:2,name:'Boots',worn:true},{token:3,name:'Temporary scripted piece',blocked:true}],
      presets: [{id:1,name:'Adventuring',pieces:[{name:'Steel Armor',token:0,available:true},{name:'Boots',token:2,available:true}]},
        {id:2,name:'Stored at home',pieces:[{name:'Missing robe',token:-1,available:false}]}] };
    window.sendPlayerOutfitFixture = () => window.dovahhubSetPlayerOutfits(JSON.parse(JSON.stringify(playerOutfitFixture)));
    window.dovahhubPlayerOutfitsGet = () => { playerOutfitCalls.refreshes++; playerOutfitFixture.inventoryVersion++; sendPlayerOutfitFixture(); };
    window.dovahhubPlayerOutfitChange = raw => {
      const r = JSON.parse(raw); playerOutfitCalls.changes.push(r);
      if (window.playerOutfitReject) { window.dovahhubPlayerOutfitResult({epoch:r.epoch,ok:false,message:'Rejected test request'}); return; }
      if (r.action === 'capture' || r.action === 'save') {
        const tokens = r.action === 'capture' ? playerOutfitFixture.inventory.filter(x=>x.worn).map(x=>x.token) : r.tokens;
        const id = r.id || Math.max(0,...playerOutfitFixture.presets.map(x=>x.id))+1;
        playerOutfitFixture.presets = playerOutfitFixture.presets.filter(x=>x.id!==id);
        playerOutfitFixture.presets.push({id,name:r.name,pieces:tokens.map(token=>({token,name:playerOutfitFixture.inventory.find(x=>x.token===token).name,available:true}))});
      }
      if (r.action === 'remove') playerOutfitFixture.presets = playerOutfitFixture.presets.filter(x=>x.id!==r.id);
      if (r.action === 'equip') {
        const outfit=playerOutfitFixture.presets.find(x=>x.id===r.id);
        playerOutfitFixture.inventory.forEach(x=>{x.worn=outfit.pieces.some(p=>p.token===x.token);});
      }
      window.dovahhubPlayerOutfitResult({epoch:r.epoch,ok:true,message:'Simulated outfit action succeeded'});
      playerOutfitFixture.inventoryVersion++; sendPlayerOutfitFixture();
    };
    window.dovahhubLoadPersonPortrait = raw => playerOutfitCalls.previews.push(JSON.parse(raw));
    window.dovahhubGetPeopleStatus = raw => window.dovahhubPeopleStatus({generation:JSON.parse(raw).generation,status:'Ready'});
    window.dovahhubWardrobeGet = () => {};
    window.dovahhubWardrobePreview = raw => playerOutfitCalls.npc.push(JSON.parse(raw));
    window.dovahhubWardrobeCancel = raw => playerOutfitCalls.npc.push(JSON.parse(raw));
    window.dovahhubSetModules([]); document.documentElement.dataset.theme='skyrim-pink';
    window.dovahhubSetWardrobe({outfits:[{id:11,name:'Companion outfit',items:[]}],assignments:{}});
    window.dovahhubSetCompanions({companions:[{id:'Test.esp:123',name:'Test companion',refId:123,loaded:true,following:true}]});
    sendPlayerOutfitFixture();
  });
  return 'Installed simulated player/companion data';
}
