// node tests/module-host-browser-check.js --check tests/now-browser-check.js [screenshot.png]
// DHUB-100/102/103: the Now page. Hidden in game; a full snapshot then diffs (a key set to null goes); the place,
// time, bars, effects, followers (down marked), fight and Chronicle lines; quick actions, with a confirm sheet for
// destructive ones and greyed when the device can't act; other mods' "now" sections, stale ones marked. Simulated
// native; never Skyrim proof.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const tab = document.querySelector('.hearth-route-tab[data-route="now"]');
  verify(tab && tab.hidden && tab.dataset.group === 'people', 'Now is a People tab, hidden in game');
  tab.hidden = false;  // as now.js does in a browser
  tab.click();
  const sent = [];
  window.dovahhubRemoteAction = raw => sent.push(JSON.parse(raw));
  window.dovahhubNow({ available: true, place: 'Riverwood', hold: 'Whiterun Hold', time: '4:12 PM', date: 'Tirdas, 29th of Last Seed',
    health: [182, 240], magicka: [95, 150], stamina: [210, 210], effects: [{ name: 'Fortify Archery', left: 270 }, { name: 'Well Rested', left: -1 }],
    followers: [{ name: 'Lydia', health: [210, 240], state: 'following' }, { name: "J'zargo", health: [0, 180], state: 'down' }],
    fight: { inCombat: true, dealt: 1284, taken: 312, kills: 3, biggest: 120 }, chronicle: [{ speaker: 'Lydia', text: "I'm sworn to carry your burdens.", hour: 16 }],
    canAct: true, actions: [{ id: 'loadout.1', title: 'Battlemage' }, { id: 'works.dumpAll', title: 'Dump all', confirm: true, confirmText: 'Everything not worn goes into the sorter.' },
      { id: 'loadout.2', title: 'Archer', available: false }],
    sections: [{ module: 'stable', title: 'Horses', moduleTitle: 'DovahStable', rows: [{ label: 'Frost', value: 'Waiting by Riverwood' }] },
      { module: 'works', title: 'Sorter network', stale: true, age: 12, rows: [{ label: 'Waiting to sort', value: '14 items' }] }] }, true);
  await wait(30);
  verify(document.getElementById('now-place').textContent === 'Riverwood' && /Whiterun Hold · 4:12 PM, Tirdas/.test(document.getElementById('now-when').textContent), 'the place, hold, time and date');
  verify(document.querySelectorAll('#now-bars .wf-now__bar').length === 3 && /182\/240/.test(document.getElementById('now-bars').textContent), 'health, magicka and stamina');
  verify(/FortifyArchery4:30/.test(document.getElementById('now-effects').textContent.replace(/\s/g, '')), 'effects with the time left');
  verify(document.querySelector('#now-followers .is-down') && /down/.test(document.querySelector('#now-followers .is-down').textContent), 'a follower who is down is marked');
  verify(/Damage done1,284/.test(document.getElementById('now-fight').textContent) && /in combat/.test(document.getElementById('now-fight-state').textContent), 'the fight');
  verify(!document.getElementById('now-chronicle-card').hidden && /sworn to carry/.test(document.getElementById('now-chronicle').textContent), 'the Chronicle lines');
  // A diff: only what changed; null removes.
  window.dovahhubNow({ health: [100, 240], chronicle: null }, false);
  await wait(20);
  verify(/100\/240/.test(document.getElementById('now-bars').textContent) && document.getElementById('now-place').textContent === 'Riverwood', 'a diff changes only its keys');
  verify(document.getElementById('now-chronicle-card').hidden, 'a key set to null goes');
  // Quick actions (DHUB-102).
  const buttons = Array.from(document.querySelectorAll('#now-actions button'));
  verify(buttons.length === 3 && buttons[2].disabled, 'quick actions; one that can\'t be used now is greyed');
  buttons[0].click();
  verify(sent.length === 1 && sent[0].id === 'loadout.1' && sent[0].confirmed === false, 'a quick action is sent');
  buttons[1].click();
  verify(sent.length === 1 && !document.getElementById('now-confirm').hidden && /sorter/.test(document.getElementById('now-confirm-text').textContent), 'a destructive one asks first');
  document.getElementById('now-confirm-yes').click();
  verify(sent.length === 2 && sent[1].id === 'works.dumpAll' && sent[1].confirmed === true && document.getElementById('now-confirm').hidden, 'and is sent once confirmed');
  window.dovahhubRemoteResult({ ok: false, message: "Dump all didn't run: you were in dialogue for 5 seconds." });
  verify(!document.getElementById('now-notice').hidden && /in dialogue for 5 seconds/.test(document.getElementById('now-notice').textContent), 'why an action didn\'t run is shown');
  window.dovahhubNow({ canAct: false }, false);
  await wait(20);
  verify(Array.from(document.querySelectorAll('#now-actions button')).every(b => b.disabled), 'a device without Actions can only look');
  // Other mods' "now" sections (DHUB-103).
  const cards = document.querySelectorAll('#now-sections .wf-now__card');
  verify(cards.length === 2 && /Frost/.test(cards[0].textContent) && cards[1].classList.contains('is-stale') && /not updated · 12 s/.test(cards[1].textContent), 'other mods\' sections, a stale one marked');
  // API review M3: a patch that changes only health keeps the same buttons, so a tap during it still clicks and the
  // pad's highlight stays on the action.
  window.dovahhubNow({ canAct: true }, false);
  await wait(20);
  const kept = Array.from(document.querySelectorAll('#now-actions button'));
  kept[0].focus();
  const sectionCard = document.querySelector('#now-sections .wf-now__card');
  window.dovahhubNow({ health: [90, 240] }, false);
  await wait(20);
  window.dovahhubNow({ health: [80, 240], effects: [] }, false);
  await wait(20);
  const still = Array.from(document.querySelectorAll('#now-actions button'));
  verify(still.length === 3 && still.every((b, i) => b === kept[i]) && document.activeElement === kept[0], 'health patches keep the quick-action buttons and the focus on them');
  verify(still[0].getAttribute('data-meridian-id') === 'now-action-loadout.1' && still[1].getAttribute('data-meridian-id') === 'now-action-works.dumpAll', 'each quick action has a stable pad id');
  verify(document.querySelector('#now-sections .wf-now__card') === sectionCard, 'sections that didn\'t change aren\'t rebuilt');
  const originalActions = [{ id: 'loadout.1', title: 'Battlemage' }, { id: 'works.dumpAll', title: 'Dump all', confirm: true, confirmText: 'Everything not worn goes into the sorter.' },
    { id: 'loadout.2', title: 'Archer', available: false }];
  window.dovahhubNow({ actions: [{ id: 'loadout.1', title: 'Spellsword' }, originalActions[1]] }, false);
  await wait(20);
  const renamed = Array.from(document.querySelectorAll('#now-actions button'));
  verify(renamed.length === 2 && renamed[0] === kept[0] && /Spellsword/.test(renamed[0].textContent) && !kept[2].isConnected, 'a renamed action keeps its button; a removed one goes');
  const sentBefore = sent.length;
  renamed[0].click();
  verify(sent.length === sentBefore + 1 && sent[sent.length - 1].id === 'loadout.1', 'a kept button runs its current action');
  sent.pop();
  // API review L13: a null row or section from an add-on is left out; the rest still show, and later patches still render.
  const originalSections = [{ module: 'stable', title: 'Horses', moduleTitle: 'DovahStable', rows: [{ label: 'Frost', value: 'Waiting by Riverwood' }] },
    { module: 'works', title: 'Sorter network', stale: true, age: 12, rows: [{ label: 'Waiting to sort', value: '14 items' }] }];
  window.dovahhubNow({ sections: [null, 7, { module: 'stable', title: 'Horses', rows: [null, 'x', { label: 'Frost', value: 'Waiting' }] }] }, false);
  await wait(20);
  verify(document.querySelectorAll('#now-sections .wf-now__card').length === 1 && /FrostWaiting/.test(document.getElementById('now-sections').textContent.replace(/\s/g, '')), 'a malformed section or row is left out; the rest show');
  window.dovahhubNow({ place: 'Rorikstead', actions: originalActions, sections: originalSections }, false);
  await wait(20);
  verify(document.getElementById('now-place').textContent === 'Rorikstead' && document.querySelectorAll('#now-sections .wf-now__card').length === 2, 'and the page still renders after it');
  window.dovahhubNow({ canAct: true }, false);
  document.querySelectorAll('#now-actions button')[1].click();
  verify(!document.getElementById('now-confirm').hidden, 'a confirmation was open before the save changed');
  window.dovahhubNow({ available: false }, true);
  await wait(20);
  verify(/Waiting for the game/.test(document.getElementById('now-place').textContent), 'no save loaded: it waits');
  verify(getComputedStyle(document.getElementById('now-grid')).display === 'none', 'the old character’s cards and actions are hidden during the load');
  verify(document.getElementById('now-confirm').hidden, 'the old confirmation is dismissed');
  document.getElementById('now-confirm-yes').click();
  verify(sent.length === 2, 'the old confirmation cannot send an action');
  window.dovahhubNow({ available: true, place: 'Solitude' }, false);
  verify(!document.getElementById('now-grid').hidden && document.getElementById('now-place').textContent === 'Solitude', 'the next save can display its data');
  verify(!document.getElementById('now-followers').textContent.includes('Lydia') && !document.querySelector('#now-actions button'), 'the next save starts without the previous followers and actions');
  // DHUB-208: a phone reconnecting after a save switch gets a full snapshot of the new save with no "not available"
  // first. A confirm sheet opened on the last save closes and sends nothing; one opened on the new save sends its save.
  const dump = () => Array.from(document.querySelectorAll('#now-actions button')).find(b => /Dump all/.test(b.textContent));
  const sheet = document.getElementById('now-confirm');
  window.dovahhubNow({ available: true, save: 5, place: 'Whiterun', canAct: true, actions: originalActions }, true);
  await wait(20);
  dump().click();
  verify(!sheet.hidden, 'DHUB-208: a confirm sheet open on save 5');
  window.dovahhubNow({ health: [70, 240] }, false);
  verify(!sheet.hidden, 'a patch with no save keeps it open');
  const before208 = sent.length;
  window.dovahhubNow({ available: true, save: 6, place: 'Markarth', canAct: true, actions: originalActions }, true);
  await wait(20);
  verify(sheet.hidden, 'a full snapshot for save 6 closes the sheet opened on save 5');
  document.getElementById('now-confirm-yes').click();
  verify(sent.length === before208, 'and nothing is sent for it');
  dump().click();
  verify(!sheet.hidden, 'a fresh sheet on save 6');
  document.getElementById('now-confirm-yes').click();
  verify(sent.length === before208 + 1 && sent[sent.length - 1].id === 'works.dumpAll' && sent[sent.length - 1].confirmed === true && sent[sent.length - 1].save === 6, 'sends with save 6: ' + JSON.stringify(sent[sent.length - 1]));
  dump().click();
  window.dovahhubNow({ save: 7 }, false);
  verify(sheet.hidden, 'a patch carrying another save closes it too');
  tab.hidden = true;
  return checks;
};
