// Exercise the actual People renderer with simulated snapshots; no game writes.
async page => {
  const checks=[];
  const cases=[
    ['game rank',{relationship:'Friend'},'Friend'],
    ['automatic encounter',{relationship:'Ally',encounters:1},'Lover'],
    ['manual rank',{relationship:'Trusted',relationshipAuto:'Friend'},'Trusted'],
    ['manual overrides encounter',{relationship:'Trusted',relationshipAuto:'Ally',encounters:2},'Trusted'],
    ['hostile overrides rank',{relationship:'Lover',hostile:true,encounters:2},'Hostile'],
    ['no rank',{relationship:''},'Acquaintance'],
    ['custom parentheses are part of name',{relationship:'Friend (Guild)',relationshipAuto:'Friend'},'Friend (Guild)']
  ];
  await page.getByRole('tab',{name:'People',exact:true}).click();
  for(const [label,fields,expected] of cases){
    await page.evaluate(fields=>window.dovahhubSetPeople({customRanks:['Trusted','Friend (Guild)'],people:[{
      id:'Test.esp:123',name:'Sally',race:'Nord',female:true,loaded:false,refId:123,...fields
    }]}),fields);
    const text=await page.locator('#person-fact-relationship').textContent();
    if(text!==expected)throw Error(label+': '+text+' != '+expected);
    checks.push(label);
  }
  return checks;
}
