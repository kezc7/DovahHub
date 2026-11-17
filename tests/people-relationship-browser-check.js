// Exercise the actual People renderer with simulated snapshots; no game writes.
async page => {
  // The tab bar shows one group at a time: open the tab's group first, as a player does.
  const openTab=async name=>{const group=await page.evaluate(n=>{const t=Array.from(document.querySelectorAll('.hearth-route-tab')).find(b=>b.textContent.trim()===n);return t?t.dataset.group:'';},name);if(group)await page.locator('.wf-nav-group[data-group="'+group+'"]').click();const tab=page.getByRole('tab',{name,exact:true});if(await tab.getAttribute('aria-selected')!=='true')await tab.click();};
  const checks=[];
  const cases=[
    ['game rank',{relationship:'Friend'},'Friend'],
    ['an encounter keeps the game rank (DHUB-127)',{relationship:'Ally',encounters:1},'Ally'],
    ['manual rank',{relationship:'Trusted',relationshipAuto:'Friend'},'Trusted'],
    ['manual overrides encounter',{relationship:'Trusted',relationshipAuto:'Ally',encounters:2},'Trusted'],
    ['hostile overrides rank',{relationship:'Lover',hostile:true,encounters:2},'Hostile'],
    ['no rank',{relationship:''},'Acquaintance'],
    ['custom parentheses are part of name',{relationship:'Friend (Guild)',relationshipAuto:'Friend'},'Friend (Guild)']
  ];
  await openTab('People');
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
