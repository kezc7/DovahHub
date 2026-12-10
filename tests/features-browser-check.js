// node tests/module-host-browser-check.js --check tests/features-browser-check.js [shot.png]
// DHUB-213 (merge cut 1, DHUB-210's signed-off design): Settings > Features at the top of Settings, Damage and its
// indented "Show damage numbers", each a switch sent to native and shown as native last sent it; the restart note for a
// switch changed since the start, or the old DovahDamage.dll's note; and the Damage tab at the end of Journey with the
// weapon icon, not under Integrations. DHUB-215 (merge cut 3): Heraldry's row between Damage's and Mod menus, its own
// switch and note, and the Herald tab at the end of Character with the shield icon. Simulated native, never Skyrim proof.
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const sent = [];
  window.dovahhubSetFeature = raw => sent.push(JSON.parse(raw));
  const features = (damage, numbers, running, note) => ({ damage, damageNumbers: numbers, running: running || { damage: true, damageNumbers: true, oldDamageDll: false }, note: note || '' });
  const base = { language: 'en', controllerAvailable: true, controllerEnabled: true, openModifier: 'leftShoulder', openButton: 'south', theme: 'skyrim' };
  window.dovahhubSetSettings(Object.assign({ features: features(true, true) }, base));
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  await wait(80);

  const body = document.querySelector('[data-route-panel="settings"] .hearth-settings-body');
  const section = document.getElementById('settings-features');
  verify(section && body.firstElementChild === section, 'Features is the first section of Settings, above Language');
  verify(section.querySelector('.hearth-detail-kicker').textContent.trim() === 'Features', 'under its own kicker');
  verify(section.lastElementChild.classList.contains('hearth-rule'), 'with a rule before Language');
  const damage = document.getElementById('feature-damage'), numbers = document.getElementById('feature-damage-numbers');
  const restart = document.getElementById('feature-restart');
  verify(damage.classList.contains('wf-check') && damage.getAttribute('role') === 'checkbox' && numbers.classList.contains('wf-check'),
    'both are DovahHub\'s own switches (wf-check), no native control');
  verify(section.querySelectorAll('select, input').length === 0, 'no native <select> or input');
  verify(numbers.closest('.dv-setting-row').classList.contains('dv-setting-row--sub') &&
    parseFloat(getComputedStyle(numbers.closest('.dv-setting-row')).paddingLeft) > parseFloat(getComputedStyle(damage.closest('.dv-setting-row')).paddingLeft),
    'Show damage numbers sits indented under Damage');
  verify(damage.getAttribute('aria-checked') === 'true' && numbers.getAttribute('aria-checked') === 'true' && !numbers.disabled && restart.hidden,
    'both on, as a new install has them, and no note');
  verify(!section.textContent.includes('Keepsakes'), 'no Keepsakes row before its own cut');
  // DHUB-215: the rows in DHUB-210's order: Damage, Show damage numbers, Heraldry, Mod menus
  const order = Array.from(section.querySelectorAll('.wf-check')).map(check => check.id);
  verify(order.join() === 'feature-damage,feature-damage-numbers,feature-heraldry,feature-menu', 'Damage, its numbers, Heraldry, then Mod menus');

  // turning Damage off: one change sent, the numbers can't be on without it
  damage.click();
  await wait(20);
  verify(sent.length === 1 && sent[0].name === 'damage' && sent[0].on === false, 'Damage off sends one change, for it');
  verify(numbers.getAttribute('aria-checked') === 'false' && numbers.disabled, 'with Damage off its numbers show off and can\'t be changed');
  numbers.click();
  await wait(20);
  verify(sent.length === 1, 'and pressing them sends nothing');
  // native answers with what it saved, and the note for the next start
  window.dovahhubSetSettings(Object.assign({ outcome: 'featureSaved', features: features(false, true, null, 'damageOff') }, base));
  await wait(30);
  verify(!restart.hidden && restart.textContent === 'Damage is turned off. Start the game again for the change to take effect.' &&
    restart.classList.contains('is-warning'), 'the restart note says what changes at the next start');
  verify(damage.getAttribute('aria-checked') === 'false' && numbers.disabled, 'the switches show what native saved');

  // on again, then the numbers off
  damage.click();
  await wait(20);
  verify(sent.length === 2 && sent[1].name === 'damage' && sent[1].on === true && !numbers.disabled, 'Damage on again');
  window.dovahhubSetSettings(Object.assign({ features: features(true, true, null, '') }, base));
  await wait(30);
  verify(restart.hidden, 'back as it started: no note');
  numbers.click();
  await wait(20);
  verify(sent.length === 3 && sent[2].name === 'damageNumbers' && sent[2].on === false, 'the numbers switch sends its own change');
  window.dovahhubSetSettings(Object.assign({ features: features(true, false, null, 'damageNumbersOff') }, base));
  await wait(30);
  verify(restart.textContent.startsWith('Damage numbers are turned off.') && damage.getAttribute('aria-checked') === 'true', 'its own note; Damage stays on');

  // the old DLL still installed
  window.dovahhubSetSettings(Object.assign({ features: features(true, true, { damage: false, damageNumbers: false, oldDamageDll: true }, 'oldDamageDll') }, base));
  await wait(30);
  verify(restart.textContent === 'DovahDamage is now part of DovahHub. Untick the old DovahDamage mod in your mod manager.', 'the old DLL\'s note');

  // DHUB-214: Mod menus (the list of mod menus), its own switch and its own note under it
  const menu = document.getElementById('feature-menu'), menuNote = document.getElementById('feature-menu-note');
  window.dovahhubSetSettings(Object.assign({ features: Object.assign(features(true, true), { menu: true, menuNote: '' }) }, base));
  await wait(30);
  verify(menu && menu.getAttribute('role') === 'checkbox' && menu.getAttribute('aria-checked') === 'true' && menuNote.hidden, 'Mod menus: on, no note');
  menu.click();
  await wait(30);
  const menuSent = sent[sent.length - 1];
  verify(menuSent.name === 'menu' && menuSent.on === false && menu.getAttribute('aria-checked') === 'false', 'it sends its own switch');
  window.dovahhubSetSettings(Object.assign({ features: Object.assign(features(true, true), { menu: false, menuNote: 'menuOff' }) }, base));
  await wait(30);
  verify(!menuNote.hidden && menuNote.textContent.startsWith('Mod menus are turned off.'), 'its restart note, under its own row');
  verify(restart.hidden, 'Damage\'s note stays empty');
  window.dovahhubSetSettings(Object.assign({ features: Object.assign(features(true, true), { menu: true, menuNote: 'menuNoMagelight' }) }, base));
  await wait(30);
  verify(menuNote.textContent.startsWith('Needs Magelight UI.'), 'on PrismaUI: Needs Magelight');
  window.dovahhubSetSettings(Object.assign({ features: Object.assign(features(true, true), { menu: true, menuNote: 'oldMenuDll' }) }, base));
  await wait(30);
  verify(menuNote.textContent === 'DovahMenu is now part of DovahHub. Untick the old DovahMenu mod in your mod manager.', 'the old DovahMenu.dll\'s note');
  // DHUB-215: Heraldry, its own switch and its own note under it
  const heraldry = document.getElementById('feature-heraldry'), heraldryNote = document.getElementById('feature-heraldry-note');
  const herald = (on, note) => Object.assign(features(true, true), { menu: true, menuNote: '', heraldry: on, heraldryNote: note });
  window.dovahhubSetSettings(Object.assign({ features: herald(true, '') }, base));
  await wait(30);
  verify(heraldry && heraldry.classList.contains('wf-check') && heraldry.getAttribute('role') === 'checkbox' &&
    heraldry.getAttribute('aria-checked') === 'true' && heraldryNote.hidden, 'Heraldry: on, as a new install has it, and no note');
  verify(heraldry.closest('.dv-setting-row').textContent.includes('Your coat of arms on shields, capes, tabards, barding and banners, edited on Character > Herald.'),
    'its description names where it is edited');
  verify(!heraldry.closest('.dv-setting-row').classList.contains('dv-setting-row--sub'), 'a row of its own, not under Damage');
  heraldry.click();
  await wait(30);
  const heraldrySent = sent[sent.length - 1];
  verify(heraldrySent.name === 'heraldry' && heraldrySent.on === false && heraldry.getAttribute('aria-checked') === 'false', 'it sends its own switch');
  window.dovahhubSetSettings(Object.assign({ features: herald(false, 'heraldryOff') }, base));
  await wait(30);
  verify(!heraldryNote.hidden && heraldryNote.textContent === 'Heraldry is turned off. Start the game again for the change to take effect.' &&
    heraldryNote.classList.contains('is-warning'), 'its restart note, under its own row (DHUB-210)');
  verify(restart.hidden && document.getElementById('feature-menu-note').hidden, 'the other notes stay empty');
  window.dovahhubSetSettings(Object.assign({ features: herald(true, 'heraldryOn') }, base));
  await wait(30);
  verify(heraldryNote.textContent.startsWith('Heraldry is turned on.') && heraldry.getAttribute('aria-checked') === 'true', 'and when turned back on');
  window.dovahhubSetSettings(Object.assign({ features: herald(true, 'oldHeraldryDll') }, base));
  await wait(30);
  verify(heraldryNote.textContent === 'DovahHeraldry is now part of DovahHub. Untick the old DovahHeraldry mod in your mod manager, and keep DovahHeraldry.esp ticked.',
    'the old DovahHeraldry.dll\'s note');
  window.dovahhubSetSettings(Object.assign({ features: herald(true, '') }, base));
  await wait(30);
  verify(heraldryNote.hidden, 'no note once the restart matches');

  window.dovahhubSetSettings(Object.assign({ features: features(true, true, { damage: false, damageNumbers: false, oldDamageDll: true }, 'oldDamageDll') }, base));
  await wait(30);

  // a settings send without features (an older native) leaves the rows as they are
  window.dovahhubSetSettings(base);
  await wait(30);
  verify(damage.getAttribute('aria-checked') === 'true' && !restart.hidden, 'a send without features changes nothing');

  // the Damage tab: at the end of Journey, with the weapon icon, not under Integrations
  window.dovahhubSetModules(['damage', 'heraldry'], [{ id: 'damage', tab: 'Damage', pageDir: 'modules/damage/', version: '0.5.0', registered: true, pageOnly: false,
    settings: { title: 'Damage', settings: [] } }, { id: 'heraldry', tab: 'Herald', pageDir: 'modules/heraldry/', version: '0.5.0', registered: true, pageOnly: false }]);
  await wait(120);
  const tab = document.querySelector('.hearth-route-tab[data-route="module-damage"]');
  const journey = Array.from(document.querySelectorAll('.hearth-route-tab[data-group="journey"]'));
  verify(tab && tab.dataset.group === 'journey' && journey[journey.length - 1] === tab, 'the Damage tab is the last of Journey');
  verify(journey[journey.length - 2].dataset.route === 'ledger', 'right after Ledger');
  verify(tab.querySelector('use').getAttribute('href') === '#st-weapon' && tab.textContent.trim() === 'Damage', 'named Damage, with the weapon icon');
  verify(!document.querySelector('.hearth-route-tab[data-group="integrations"][data-route="module-damage"]'), 'not under Integrations');
  verify(navTabs.includes(tab), 'LB/RB reaches it');
  tab.click();
  await wait(80);
  verify(!document.querySelector('[data-route-panel="module-damage"]').hidden, 'and it opens its page');

  // DHUB-215: the Herald tab, last of Character (DHUB-210-character.png), with the shield icon
  const heraldTab = document.querySelector('.hearth-route-tab[data-route="module-heraldry"]');
  const character = Array.from(document.querySelectorAll('.hearth-route-tab[data-group="character"]'));
  verify(heraldTab && character[character.length - 1] === heraldTab, 'the Herald tab is the last of Character');
  verify(character[character.length - 2].dataset.route === 'homes', 'right after Homes');
  verify(heraldTab.querySelector('use').getAttribute('href') === '#loc-shield' && heraldTab.textContent.trim() === 'Herald', 'named Herald, with the shield icon');
  verify(!document.querySelector('.hearth-route-tab[data-group="integrations"][data-route="module-heraldry"]'), 'not under Integrations');
  verify(navTabs.includes(heraldTab), 'LB/RB reaches it');
  // in another language, the tab's name is DovahHub's own word for it
  window.dovahhubSetSettings(Object.assign({}, base, { language: 'de' }));
  await wait(300);
  verify(heraldTab.textContent.trim() === 'Herold' && tab.textContent.trim() !== 'Damage', 'Herald and Damage follow DovahHub\'s language');
  window.dovahhubSetSettings(base);
  await wait(300);
  return checks;
};
