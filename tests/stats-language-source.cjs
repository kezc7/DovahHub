// DHUB-61: every vanilla stat the engine table holds has a catalogue name, the page names a counter by
// it, and the category rail uses the game's menu words (Combat, not "fight"; Quests).
const fs = require('node:fs'), assert = require('node:assert/strict');
const page = require('./lib/source.cjs').readPage();  // DHUB-195
const en = new Set(Object.values(JSON.parse(fs.readFileSync('web/locales/en.json', 'utf8'))));
const fr = JSON.parse(fs.readFileSync('web/locales/fr.json', 'utf8'));
const key = e => 's_' + require('node:crypto').createHash('sha1').update(e).digest('hex').slice(0, 12);
const vanilla = ['Locations Discovered', 'Dungeons Cleared', 'Days Passed', 'Hours Slept', 'Gold Found', 'Most Gold Carried', 'Skill Increases', 'Stores Invested In', 'Necks Bitten', 'Mauls',
  'Quests Completed', 'Misc Objectives Completed', "Thieves' Guild Quests Completed", 'Questlines Completed', 'People Killed', 'Automatons Killed', 'Backstabs', 'Bunnies Slaughtered',
  'Dragon Souls Collected', 'Words Of Power Learned', 'Times Shouted', 'Souls Trapped', 'Magic Items Made', 'Armor Made', 'Nirnroots Found', 'Wings Plucked',
  'Total Lifetime Bounty', 'Largest Bounty', 'Items Pickpocketed', 'Jail Escapes', 'Trespasses', 'Eastmarch Bounty', 'The Pale Bounty', 'Tribal Orcs Bounty', 'Winterhold Bounty'];
for (const name of vanilla) assert(en.has(name), 'the catalogue names ' + name);
assert(page.includes('DovahHubI18n.setText(name, statName(stat));') && page.includes('return typeof known === \'object\' ? known : stat.label;'), 'a counter by its catalogue name, a mod\'s by its label');
assert(page.includes('<span data-i18n="s_eca701b5e1d8">Quests</span>') && page.includes("return category === 'Quest' ? P('Quests') : DovahHubI18n.ui(category);"));
assert.equal(fr[key('Combat')], 'Combat');
assert.equal(fr[key('Quests')], 'Quêtes');
console.log('PASS stats language: vanilla counters named from the catalogue, mods keep their label; rail in the game\'s words');
