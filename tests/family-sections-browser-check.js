// node tests/module-host-browser-check.js --check tests/family-sections-browser-check.js
// The Family page's details carry other mods' rows (AddSection "family"), and a row can be a button that sends the
// module "sectionAction" through the relay, as DovahHeraldry's family gallery needs. Simulated native; never Skyrim
// proof.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (predicate, what) => { for (let i = 0; i < 150; ++i) { if (predicate()) return; await wait(30); } throw new Error('Timed out: ' + what); };
  const key = refId => 'Skyrim.esm|0x' + refId.toString(16).toUpperCase();
  // Native's side: the asks, and DovahHeraldry's rows for each (a spouse and a child have arms; the other parent none).
  const asks = [], calls = [];
  let reset = false;
  window.dovahhubModuleSections = raw => {
    const ask = JSON.parse(raw); asks.push(ask);
    const actor = key(ask.refId);
    const rows = ask.role === 'spouse' ? [{ label: 'Arms', value: 'Impaled with mine' }, { label: 'Blazon', value: 'Vert, a mullet Or' }, { label: 'Their arms', value: 'Edit their arms', action: 'edit' }]
      : ask.role === 'child' ? [{ label: 'Arms', value: reset ? 'Child 1 · label' : 'Their own' }].concat(reset ? [] : [{ label: 'Family arms', value: 'Use the family arms', action: 'family-reset' }, { label: 'Bad', value: 'Broken', action: 'x' }])
      : [];
    setTimeout(() => window.dovahhubModuleSectionsReply(ask.token, ask.tab, rows.length ? [{ module: 'heraldry', title: 'Coat of arms', actor: actor, rows: rows }] : []), 10);
  };
  window.dovahhubModuleCall = raw => {
    const call = JSON.parse(raw); calls.push(call);
    if (call.request === 'sectionAction' && call.payload.action === 'family-reset') reset = true;
    setTimeout(() => window.dovahhubModuleReply(call.token, call.payload.action === 'family-reset' ? { message: 'Lucia bears the family arms again.' } : {}), 10);
  };
  window.dovahhubSetModules(['heraldry'], [{ id: 'heraldry', tab: '', pageDir: '', version: '0.4.28', registered: true, pageOnly: false, sections: { family: 'Coat of arms' } }]);
  document.querySelector('.hearth-route-tab[data-route="family"]').click();
  window.dovahhubSetFamily({ available: true, epoch: 5, player: { name: 'Cerberus' }, providers: [], members: [
    { id: 1, actor: 0x13BAB, name: 'Ysolda', role: 'spouse', stage: 'adult', source: 'Marriage' },
    { id: 2, actor: 0x201, name: 'Lucia', role: 'child', stage: 'child', parentage: 'adopted', otherParent: 0x13BAB, otherParentName: 'Ysolda', source: 'Hearthfire' },
    { id: 3, actor: 0, name: 'Baby record', role: 'child', stage: 'baby', otherParent: 0, source: 'Manual' },
    { id: 4, actor: 0x203, name: 'Runa', role: 'child', stage: 'child', otherParent: 0x900, otherParentName: 'Elana Darkfire', source: 'Manual' }
  ] });
  const tree = document.getElementById('family-tree'), details = document.getElementById('family-details');
  const blocks = () => details.querySelector('[data-module-sections="family"]');
  const open = id => tree.querySelector('[data-meridian-id="' + id + '"]').click();

  open('family-parent-' + 0x13BAB);
  await until(() => blocks() && !blocks().hidden, 'the spouse rows');
  verify(asks.at(-1).tab === 'family' && asks.at(-1).refId === 0x13BAB && asks.at(-1).role === 'spouse', 'a spouse shown asks for the family rows, as a spouse');
  verify(blocks().querySelector('.hearth-detail-kicker').textContent === 'Coat of arms' && Array.from(blocks().querySelectorAll('dt')).map(d => d.textContent).join() === 'Arms,Blazon,Their arms', 'the module\'s rows are drawn under its title in the spouse\'s details');
  const edit = blocks().querySelector('button.wf-module-section-action');
  verify(edit && edit.textContent === 'Edit their arms', 'a row with an action is a button');
  edit.click();
  await until(() => calls.length === 1, 'the action');
  verify(calls[0].module === 'heraldry' && calls[0].request === 'sectionAction' && calls[0].payload.tab === 'family' && calls[0].payload.actor === key(0x13BAB) && calls[0].payload.action === 'edit', 'a press sends the module "sectionAction" with the tab, the actor and the action');

  open('family-2');
  await until(() => asks.at(-1).refId === 0x201 && blocks() && !blocks().hidden, 'the child rows');
  verify(asks.at(-1).role === 'child', 'a child shown asks as a child');
  verify(blocks().querySelectorAll('button.wf-module-section-action').length === 2, 'each action row is its own button');
  const before = asks.length;
  blocks().querySelector('button.wf-module-section-action').click();
  await until(() => asks.length > before && blocks().textContent.includes('Child 1 · label'), 'the rows again');
  verify(blocks().textContent.includes('Lucia bears the family arms again.'), 'the module\'s message shows under its rows');
  verify(!blocks().querySelector('button.wf-module-section-action'), 'the rows are asked again after the press, so the reset shows at once');

  const asked = asks.length;
  open('family-3');
  await wait(150);
  verify(asks.length === asked && !blocks(), 'a record with no NPC asks for nothing');
  open('family-parent-' + 0x900);
  await until(() => asks.length > asked, 'the other parent ask');
  verify(asks.at(-1).role === 'parent' && asks.at(-1).refId === 0x900, 'another parent asks as a parent');
  await wait(100);
  verify(blocks().hidden, 'a module with nothing to say shows nothing');

  // A late reply for someone shown before is dropped.
  open('family-2');
  await until(() => blocks() && !blocks().hidden, 'the child again');
  const stale = asks.at(-2);
  window.dovahhubModuleSectionsReply(stale.token, 'family', [{ module: 'heraldry', title: 'Wrong', actor: key(0x900), rows: [{ label: 'x', value: 'y' }] }]);
  verify(!blocks().textContent.includes('Wrong'), 'an older ask\'s reply is ignored');
  return checks;
};
