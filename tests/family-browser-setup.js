// Playwright CLI run-code fixture; simulated data only, never Skyrim proof.
async page => {
  return await page.evaluate(() => {
    window.familyTestCalls = { changes: [], searches: [], refreshes: 0 };
    const spouses = [100,101,102].map((actor,i) => ({ id:i+1,actor,name:'Spouse '+(i+1),role:'spouse',parentage:'unspecified',stage:'adult',source:'Manual',otherParent:0,adopted:false,actorInfo:{location:'Family home',dead:false,disabled:false} }));
    const children = Array.from({length:12},(_,i)=>({id:i+4,actor:i?200+i:0,name:i?'Child '+i:'Baby record',role:'child',parentage:i%3?'biological':'adopted',stage:i===0?'baby':i===1?'training':i===2?'adult':'child',source:'Manual',otherParent:i%3?100:0,otherParentName:i%3?'Spouse 1':'Unspecified',adopted:i%3===0,actorInfo:i?{location:i===1?'Training':'Family home',dead:false,disabled:false}:null}));
    window.familyFixture = {available:true,epoch:11,player:{name:'Cerberus'},members:spouses.concat(children),providers:[{name:'Preview fixture',status:'Simulated only; no Skyrim runtime data'}]};
    window.dovahhubFamilyGet = () => {familyTestCalls.refreshes++; window.dovahhubSetFamily(familyFixture);};
    window.dovahhubFamilyChange = raw => {
      const m=JSON.parse(raw);familyTestCalls.changes.push(m);
      if(m.action==='remove') familyFixture.members=familyFixture.members.filter(x=>x.id!==m.id);
      else {
        if(m.actor && familyFixture.members.some(x=>x.actor===m.actor && x.id!==m.id && x.id!==m.mergeId)) {window.dovahhubFamilyResult({epoch:m.epoch,ok:false,message:'That NPC is already on your family tree.'});return;}
        if(m.mergeId)familyFixture.members=familyFixture.members.filter(x=>x.id!==m.mergeId);
        if(!m.id)m.id=Math.max(0,...familyFixture.members.map(x=>x.id))+1;
        familyFixture.members=familyFixture.members.filter(x=>x.id!==m.id);
        familyFixture.members.push(Object.assign(m,{source:'Manual',otherParentName:m.otherParent===100?'Spouse 1':'Unspecified'}));
      }
      window.dovahhubFamilyResult({epoch:m.epoch,ok:true,message:'Saved preview record; simulated only.'});window.dovahhubSetFamily(familyFixture);
    };
    window.dovahhubFamilySearch = raw => {
      const q=JSON.parse(raw);familyTestCalls.searches.push(q);
      window.dovahhubFamilyCandidates({epoch:familyFixture.epoch,query:q.query,more:false,candidates:[{actor:900,name:'New child',location:'Whiterun',race:'Nord'},{actor:901,name:'New child',location:'Riften',race:'Nord'},{actor:201,name:'Child 1',location:'Family home',race:'Nord'}]});
    };
    window.dovahhubSetModules([]);document.documentElement.dataset.theme='skyrim-pink';
    window.dovahhubSetFamily(familyFixture);
    return {spouses:3,children:12};
  });
}
