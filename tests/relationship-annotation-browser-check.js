async page=>{
  // The tab bar shows one group at a time: open the tab's group first, as a player does.
  const openTab=async name=>{const group=await page.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await page.locator('.wf-nav-group[data-group="'+group+'"]').click();const tab=page.getByRole('tab',{name,exact:true});if(await tab.getAttribute('aria-selected')!=='true')await tab.click();};
  const checks=[];
  await openTab('Relationships');
  for(const [fields,expected] of [
    [{relationship:'Wives',relationshipAuto:'Ally',encounters:1},'Wives'],
    [{relationship:'Lover',relationshipAuto:'Friend'},'Lover'],
    [{relationship:'Friend'},'Friend'],
    [{relationship:'Ally',encounters:1},'Ally'],  // DHUB-127: an encounter never makes a Lover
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
