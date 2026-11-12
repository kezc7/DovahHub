// node tests/module-host-browser-check.js --check tests/ledger-browser-check.js [screenshot.png]
// DHUB-104/105: the Ledger tab under Journey. It asks native for a range and category, lists entries newest first under
// game-day headers, counts the categories on the rail, draws both charts, shows this session's facts, and sends the
// settings. Simulated native; never Skyrim proof.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (predicate, what) => { for (let i = 0; i < 150; ++i) { if (predicate()) return; await wait(30); } throw new Error('Timed out: ' + what); };
  const asks = [], changes = [];
  const row = (id, days, amount, balance, category, extra) => Object.assign({ id: id, days: days, amount: amount, balance: balance, category: category, note: '', place: 'Whiterun', who: '', session: 3,
    date: 'Tirdas, 29th of Last Seed, 4E 201, 2:02 PM' }, extra || {});
  const view = (range, category) => ({
    range: range, category: category, epoch: 4, now: 30.4, available: true, inRange: 5, matched: 5,
    rows: [row(5, 30.2, 1170, 2520, 'trade', { who: 'Belethor', sold: 14, bought: 2, bestName: 'Dwarven Bow', bestValue: 270 }),
      row(4, 30.1, -1000, 1350, 'horses', { note: 'Bought Frost', module: 'stable' }), row(3, 30.05, -60, 2350, 'training', { who: 'Faendal' }),
      row(2, 29.9, 412, 2410, 'loot', { place: 'Bleak Falls Barrow', date: 'Morndas, 28th of Last Seed, 4E 201, 9:48 PM' }),
      row(1, 29.7, 890, 1998, 'reward', { who: 'Lucan Valerius', date: 'Morndas, 28th of Last Seed, 4E 201, 6:05 PM' })].filter(r => category === 'all' || r.category === category),
    counts: { trade: 1, horses: 1, training: 1, loot: 1, reward: 1 },
    totals: { trade: { income: 1170, spending: 0 }, horses: { income: 0, spending: 1000 }, training: { income: 0, spending: 60 }, loot: { income: 412, spending: 0 }, reward: { income: 890, spending: 0 } },
    balance: [[25, 310], [27, 650], [29, 1998], [30, 2520]], marks: [{ days: 30.2, amount: 1170, balance: 2520, note: 'Belethor', category: 'trade' }], firstDate: 'Sundas, 24th of Last Seed, 4E 201',
    session: { earned: 2472, spent: 1060, bestName: 'Dwarven Bow', bestValue: 270 }, notes: [{ days: 30, module: 'stable', category: 'horses', note: "Shadowmere's foal", key: 'foal:1', amount: 0 }],
    assets: { gold: 2520, homes: [{ name: 'Breezehome', value: 5000 }, { name: 'Tundra Homestead', value: null }], modules: [{ module: 'works', title: 'Sorter network', rows: [{ label: 'Stored', value: 3410 }] }], netWorth: 10930 },
    hauls: [{ place: 'Bleak Falls Barrow', haul: 1108, found: 412, carried: 996, bought: 300, cleared: true }], inRun: null, settings: { enabled: true, keepDays: 90 }, records: { biggestPurchase: 0, biggestPurchaseName: '' }
  });
  window.dovahhubLedgerGet = raw => { const ask = JSON.parse(raw); asks.push(ask); setTimeout(() => window.dovahhubSetLedger(view(ask.range, ask.category)), 10); };
  window.dovahhubLedgerChange = raw => { changes.push(JSON.parse(raw)); };

  const tab = document.querySelector('.hearth-route-tab[data-route="ledger"]');
  verify(tab && tab.dataset.group === 'journey', 'Ledger is a tab in the Journey group');
  tab.click();
  await until(() => document.querySelectorAll('#ledger-list .wf-ledger-row').length === 5, 'the entries');
  verify(asks[0].range === 'week' && asks[0].category === 'all', 'it asks for this week, every category');
  const rows = Array.from(document.querySelectorAll('#ledger-list .wf-ledger-row'));
  verify(/Trade · Belethor/.test(rows[0].textContent) && /sold 14 · bought 2 · best: Dwarven Bow 270/.test(rows[0].textContent), 'a barter entry names the merchant, items sold and bought, and the best sale');
  verify(rows[0].querySelector('.wf-ledger-amount').textContent === '+1,170' && rows[0].querySelector('.wf-ledger-amount').classList.contains('is-in'), 'gold in is marked and signed');
  verify(rows[1].querySelector('.wf-ledger-amount').textContent === '−1,000' && /Bought Frost/.test(rows[1].textContent), 'a sibling\'s entry shows its note');
  verify(document.querySelectorAll('#ledger-list .hearth-loot-day').length === 2, 'entries sit under their game day');
  verify(document.querySelector('[data-ledger-count="all"]').textContent === '5' && document.querySelector('[data-ledger-count="trade"]').textContent === '1', 'the rail counts each category');
  verify(document.querySelector('#ledger-rail-modules [data-ledger-category="horses"]'), 'a sibling\'s category gets its own rail entry');
  verify(document.getElementById('ledger-fact-earned').textContent === '2,472' && /Dwarven Bow, 270/.test(document.getElementById('ledger-fact-best').textContent), 'this session: earned, spent and the best sale');
  const painted = id => { const c = document.getElementById(id); const px = c.getContext('2d').getImageData(0, 0, c.width, c.height).data; for (let i = 3; i < px.length; i += 4) if (px[i]) return true; return false; };
  verify(painted('ledger-balance') && painted('ledger-bars'), 'both charts are drawn');
  // DHUB-107: Assets and Best hauls.
  const side = document.getElementById('ledger-side-panel').textContent;
  verify(/Breezehome5,000/.test(side.replace(/\s/g, '')) && /price not known/.test(side) && /Sorter network · Stored/.test(side) && /Networth10,930/.test(side.replace(/\s+/g, '')), 'Assets: gold, homes, what other mods hold, and a net worth');
  verify(/Shadowmere's foal/.test(side), 'a sibling note shows in Assets');
  verify(/BleakFallsBarrow\+1,108/.test(side.replace(/\s/g, '')), 'the best hauls');

  document.querySelector('[data-ledger-range="all"]').click();
  await until(() => asks.length === 2, 'all time');
  verify(asks[1].range === 'all', 'All time asks again');
  await wait(40);
  verify(document.querySelector('[data-ledger-range="all"]').classList.contains('is-selected'), 'and is selected');
  document.querySelector('#ledger-rail [data-ledger-category="loot"]').click();
  await until(() => asks.length === 3, 'loot');
  await until(() => document.querySelectorAll('#ledger-list .wf-ledger-row').length === 1, 'the loot rows');
  verify(asks[2].category === 'loot' && /Bleak Falls Barrow/.test(document.getElementById('ledger-list').textContent), 'a category on the rail filters the list');
  document.getElementById('ledger-keep').value = '365';
  document.getElementById('ledger-keep').dispatchEvent(new Event('change'));
  document.getElementById('ledger-enabled').click();
  verify(changes.length === 2 && changes[0].keepDays === 365 && changes[1].enabled === false, 'the settings are sent');
  document.querySelector('#ledger-rail [data-ledger-category="all"]').click();
  await until(() => document.querySelectorAll('#ledger-list .wf-ledger-row').length === 5, 'back to all');
  // The middle column is a solid panel like the side ones (the theme's panel fill, not the see-through list shelf).
  const mainPanel = document.getElementById('ledger-main-panel'), sidePanel = document.getElementById('ledger-side-panel');
  verify(!mainPanel.classList.contains('hearth-list-panel') && getComputedStyle(mainPanel).backgroundImage === getComputedStyle(sidePanel).backgroundImage, 'the middle column sits on the same solid panel as the side');
  return checks;
};
