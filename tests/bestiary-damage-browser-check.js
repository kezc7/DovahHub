// node tests/module-host-browser-check.js --check tests/bestiary-damage-browser-check.js [shot.png]
// DHUB-72: the Bestiary shows DovahDamage's record for the selected foe's race (kills of the race, damage both ways,
// the biggest hit and the first kill) when native sends one, and looks as before when it doesn't. Simulated native.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  document.querySelector('.hearth-route-tab[data-route="bestiary"]').click();
  await wait(50);
  const block = document.getElementById('bestiary-damage');
  const fact = id => document.getElementById(id).textContent.trim();
  const base = { category: 'Undead', maxLevel: 12, firstDays: 3, firstDate: 'Morndas', firstLocation: 'Bleak Falls Barrow', lastDays: 9,
                 lastDate: 'Tirdas', lastLocation: 'Ustengrav' };

  // Without DovahDamage: no "damage" on any entry, and the block stays hidden.
  window.dovahhubSetBestiary({ entries: [Object.assign({ name: 'Draugr Scourge', race: 'Draugr', kills: 4 }, base)], dropped: 0 });
  await wait(30);
  verify(block && block.hidden, 'without DovahDamage the Bestiary looks as before');

  // With DovahDamage: the selected foe's race record.
  window.dovahhubSetBestiary({ entries: [
    Object.assign({ name: 'Draugr Scourge', race: 'Draugr', kills: 30,
                    damage: { kills: 15, hits: 60, dealt: 1500, taken: 150, biggestHit: 120, firstKillDate: '4E201-08-17' } }, base),
    Object.assign({ name: 'Mudcrab', race: 'Mudcrab', kills: 2 }, base)], dropped: 0 });
  await wait(30);
  const rows = document.querySelectorAll('#bestiary-list .hearth-list-row');
  verify(rows.length === 2, 'two foes listed');
  const draugr = Array.from(rows).find(r => r.textContent.includes('Draugr Scourge'));
  const crab = Array.from(rows).find(r => r.textContent.includes('Mudcrab'));
  draugr.click();
  await wait(20);
  verify(!block.hidden, 'a foe whose race DovahDamage has a record for shows it');
  verify(fact('bestiary-damage-kills') === '15' && fact('bestiary-damage-dealt') === '1,500' && fact('bestiary-damage-taken') === '150' &&
         fact('bestiary-damage-biggest') === '120' && fact('bestiary-damage-first') === '4E201-08-17', 'kills of the race, damage both ways, biggest hit and first kill');
  verify(fact('bestiary-detail-kills').startsWith('30'), 'DovahHub\'s own count for the foe is unchanged');
  crab.click();
  await wait(20);
  verify(block.hidden, 'a foe with no record shows none');

  // Bad values from native are shown as 0, not as text.
  window.dovahhubSetBestiary({ entries: [Object.assign({ name: 'Wolf', race: 'Wolf', kills: 1,
    damage: { kills: -3, dealt: 'lots', taken: null, biggestHit: 7.6, firstKillDate: 5 } }, base)], dropped: 0 });
  await wait(30);
  document.querySelector('#bestiary-list .hearth-list-row').click();
  await wait(20);
  verify(fact('bestiary-damage-kills') === '0' && fact('bestiary-damage-dealt') === '0' && fact('bestiary-damage-biggest') === '8' &&
         fact('bestiary-damage-first') === '—', 'bad values become 0 or a dash');

  // DHUB-108: two race forms with one name (NordRace, NordRaceVampire) are two rows; the section request names the
  // selected one by its raceKey; an entry from before 0.99.0 has none and sends none.
  const asked = [], realFor = window.dovahhubModuleSectionsFor;
  window.dovahhubModuleSectionsFor = (tab, who) => { asked.push({ tab, who }); if (realFor) realFor(tab, who); };
  window.dovahhubSetBestiary({ entries: [Object.assign({ name: 'Bandit', race: 'Nord', kills: 9, raceKey: 'Skyrim.esm|0x13746' }, base),
    Object.assign({ name: 'Bandit', race: 'Nord', kills: 5, raceKey: 'Skyrim.esm|0x88794' }, base),
    Object.assign({ name: 'Bandit', race: 'Nord', kills: 2 }, base)], dropped: 0 });
  await wait(30);
  const banditRows = Array.from(document.querySelectorAll('#bestiary-list .hearth-list-row'));
  verify(banditRows.length === 3, 'two race forms with one name, and an older entry, are three rows');
  for (const row of banditRows) { row.click(); await wait(20); }
  const keysAsked = asked.filter(a => a.tab === 'bestiary' && a.who).slice(-3).map(a => a.who.raceKey || '');
  verify(keysAsked.slice().sort().join() === ',Skyrim.esm|0x13746,Skyrim.esm|0x88794', 'each row asks with its own raceKey, the older one with none: ' + keysAsked.join(' / '));
  verify(document.querySelectorAll('#bestiary-list .hearth-list-row.is-selected').length === 1, 'and only the clicked one is selected');
  window.dovahhubModuleSectionsFor = realFor;
  return checks;
};
