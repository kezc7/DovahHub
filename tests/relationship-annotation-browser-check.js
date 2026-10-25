async page=>{
  const checks=[];
  await page.getByRole('tab',{name:'Relationships',exact:true}).click();
  for(const [fields,expected] of [
    [{relationship:'Wives',relationshipAuto:'Ally',encounters:1},'Wives'],
    [{relationship:'Lover',relationshipAuto:'Friend'},'Lover'],
    [{relationship:'Friend'},'Friend'],
    [{relationship:'Ally',encounters:1},'Lover (after an encounter)'],
    [{relationship:'Friend (Guild)',relationshipAuto:'Friend'},'Friend (Guild)']
  ]){
    await page.evaluate(fields=>window.dovahhubSetPeople({customRanks:['Wives','Friend (Guild)'],people:[{
      id:'Test.esp:123',name:'Auri',refId:123,loaded:false,race:'Wood Elf',level:53,...fields
    }]}),fields);
    const kicker=page.locator('#relationship-body .wf-rel-profile .wf-rel-kicker');
    const text=await kicker.textContent();
    if(text!==expected)throw Error('Expected '+expected+', got '+text);
    checks.push(expected);
  }
  return checks;
}
