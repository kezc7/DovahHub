// node tests/module-host-browser-check.js --check tests/family-arms-browser-check.js
// DHUB-83: the spouse's and children's coats of arms on the Family page's cards, from DovahHeraldry (0.4.23 answers
// GetArmsSvg for them), with simulated native replies. Never Skyrim proof.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (predicate, what) => { for (let i = 0; i < 150; ++i) { if (predicate()) return; await wait(30); } throw new Error('Timed out: ' + what); };
  const shield = fill => '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 200 240"><path d="M0 0h200v140q0 80-100 100Q0 220 0 140Z" fill="' + fill + '"/></svg>';
  // DovahHeraldry has arms for the spouses (100, 102) and child 201; none for child 202 or the other parent 900.
  let fill = '#c8102e';
  const armed = new Set([100, 102, 201]), asks = [];
  window.dovahhubGetArms = raw => {
    const ask = JSON.parse(raw); asks.push(ask);
    setTimeout(() => window.dovahhubArmsReply(ask.token, ask.player || armed.has(ask.refId) ? shield(fill) : ''), 10);
  };
  document.querySelector('.hearth-route-tab[data-route="family"]').click();
  const family = {
    available: true, epoch: 3, player: { name: 'Cerberus' }, providers: [],
    members: [
      { id: 1, actor: 100, name: 'Ysolda', role: 'spouse', stage: 'adult', source: 'Marriage' },
      { id: 2, actor: 102, name: 'Mjoll', role: 'spouse', stage: 'adult', source: 'Manual' },
      { id: 3, actor: 201, name: 'Lucia', role: 'child', stage: 'child', parentage: 'adopted', otherParent: 100, otherParentName: 'Ysolda', source: 'Hearthfire' },
      { id: 4, actor: 202, name: 'Sofie', role: 'child', stage: 'child', parentage: 'adopted', otherParent: 100, otherParentName: 'Ysolda', source: 'Hearthfire' },
      { id: 5, actor: 0, name: 'Baby record', role: 'child', stage: 'baby', otherParent: 0, source: 'Manual' },
      { id: 6, actor: 203, name: 'Runa', role: 'child', stage: 'child', otherParent: 900, otherParentName: 'Elana Darkfire', source: 'Manual' }
    ]
  };
  window.dovahhubSetFamily(family);
  const tree = document.getElementById('family-tree');
  const image = selector => { const card = tree.querySelector('[data-meridian-id="' + selector + '"]'); return card && card.querySelector('.wf-coat-of-arms--member'); };
  const shown = img => img && !img.hidden && img.complete && img.naturalWidth > 0;
  await until(() => shown(image('family-parent-100')) && shown(image('family-2')) && shown(image('family-3')), 'the spouse and child arms');
  verify(true, 'a spouse with children shows their arms on the parent card');
  verify(true, 'a spouse without children shows their arms on their own card');
  verify(true, 'a child DovahHeraldry has arms for shows them');
  verify(asks.some(a => a.refId === 100 && !a.player) && asks.some(a => a.refId === 102) && asks.some(a => a.refId === 201), 'each is asked for by the actor\'s refId, as the companion card is');
  await wait(200);
  verify(image('family-4').hidden && !image('family-4').getAttribute('src'), 'a child with no arms shows nothing');
  verify(image('family-5').hidden && !asks.some(a => !a.player && a.refId === 0), 'a record with no NPC asks for nothing and shows nothing');
  verify(!image('family-parent-900'), 'another parent who is not a spouse gets no arms');
  verify(tree.querySelectorAll('.wf-coat-of-arms--family').length === 1, 'the player card keeps its arms');
  verify(asks.some(a => a.player && a.view === 'impaled'), 'the player card asks for the couple arms (native falls back to the player shield)');
  verify(asks.filter(a => !a.player).every(a => a.view === 'shield'), 'spouses and children ask for their own shield');

  // In the portrait's corner: the card and the tree's rows keep their size.
  const card = tree.querySelector('[data-meridian-id="family-parent-100"]'), face = card.querySelector('.wf-family-portrait');
  const a = image('family-parent-100').getBoundingClientRect(), f = face.getBoundingClientRect();
  verify(a.left >= f.left && a.right <= f.right && a.top >= f.top && a.bottom <= f.bottom, 'the arms sit inside the portrait');
  const row = card.closest('.wf-family-parent-row').getBoundingClientRect();
  verify(card.getBoundingClientRect().bottom <= row.bottom + 1, 'the parent card still fits its row');
  verify(getComputedStyle(image('family-3')).pointerEvents === 'none', 'the arms never take the card\'s click');

  // kMsgArmsChanged: native calls dovahhubRefreshArms, and every card asks again.
  fill = '#1f5fbf';
  let before = asks.length;
  const old = image('family-3').src;
  window.dovahhubRefreshArms();
  await until(() => image('family-3').src !== old && shown(image('family-3')), 'the new arms');
  verify(asks.slice(before).filter(a => !a.player).map(a => a.refId).sort().join() === '100,102,201,202,203', 'DovahHeraldry\'s change asks again for every spouse and child');
  verify(decodeURIComponent(image('family-2').src).includes('#1f5fbf'), 'the spouse cards show the changed arms');
  verify(asks.slice(before).some(a => a.player && a.view === 'impaled'), 'the refresh keeps the player card on the couple arms');

  // Opening DovahHub asks again too.
  before = asks.length;
  window.dovahhubOpening('');
  await until(() => asks.length > before, 'the ask on open');
  verify(asks.slice(before).some(a => a.refId === 201), 'opening DovahHub asks again');
  await wait(100);

  // Arms taken away (DovahHeraldry removed or the arms cleared): the badges go.
  armed.clear();
  window.dovahhubRefreshArms();
  await until(() => image('family-parent-100').hidden && image('family-2').hidden && image('family-3').hidden, 'the badges to go');
  verify(true, 'without arms the spouse and child cards show nothing');

  // No DovahHeraldry bridge at all: nothing shows and nothing throws.
  armed.add(100); armed.add(201);
  delete window.dovahhubGetArms;
  window.dovahhubSetFamily(Object.assign({}, family, { epoch: 4 }));
  await wait(200);
  verify(tree.querySelectorAll('.wf-coat-of-arms--member:not([hidden])').length === 0, 'without DovahHeraldry no card shows arms');
  return checks;
};
