// Simulated data only; native image/render/equipment behavior is not exercised.
async page => {
  await page.evaluate(()=>{
    window.peopleCleanupCalls={prefs:[],portraits:[]};
    window.dovahhubSetPersonPrefs=raw=>peopleCleanupCalls.prefs.push(JSON.parse(raw));
    window.dovahhubSetPortrait=raw=>peopleCleanupCalls.portraits.push(JSON.parse(raw));
    window.dovahhubLoadPersonPortrait=()=>{};
    window.dovahhubGetPeopleStatus=raw=>window.dovahhubPeopleStatus({generation:JSON.parse(raw).generation,status:'Ready'});
    window.dovahhubSavePersonPortrait=()=>{};
    window.dovahhubSetModules([]);document.documentElement.dataset.theme='skyrim-pink';
    window.dovahhubSetPeople({customRanks:['Trusted'],people:[{id:'Test.esp:123',name:'Sally',refId:123,loaded:true,
      race:'Nord',female:true,relationship:'Friend',relationshipAuto:'',level:49,location:'Hjertesten Hall',hold:'The Rift',recruitable:true}]});
  });
  return 'Simulated People snapshot installed';
}
