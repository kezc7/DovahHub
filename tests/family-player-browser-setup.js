// Run after family-browser-setup.js. Simulated native head bridge, not game rendering.
async page => {
  return await page.evaluate(()=>{
    window.familyPlayerCalls={loads:[],rects:[],cameras:[],saves:[]};
    window.familyPlayerStatus='Ready';
    familyFixture.player={name:'Cerberus',refId:20,loaded:true};
    window.dovahhubLoadPersonPortrait=raw=>familyPlayerCalls.loads.push(JSON.parse(raw));
    window.dovahhubSetPeopleRect=raw=>familyPlayerCalls.rects.push(JSON.parse(raw));
    window.dovahhubSetPeopleCamera=raw=>familyPlayerCalls.cameras.push(JSON.parse(raw));
    window.dovahhubSavePersonPortrait=raw=>familyPlayerCalls.saves.push(JSON.parse(raw));
    window.dovahhubGetPeopleStatus=raw=>window.dovahhubPeopleStatus({generation:JSON.parse(raw).generation,status:familyPlayerStatus});
    window.dovahhubSetFamily(JSON.parse(JSON.stringify(familyFixture)));
    return 'Simulated player head and surface bridge installed';
  });
}
