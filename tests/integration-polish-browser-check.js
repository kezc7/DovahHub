// node tests/module-host-browser-check.js --check tests/integration-polish-browser-check.js [shot.png]
// Uses the sibling repositories' actual pages in the real host shell, with simulated native replies.
// DHUB-136: each page as the PO pushed it, read from its release tag with git, never from the sibling's working tree, so
// this check (which the release runs) gives the same answer whatever another team has half done. Move a pin when the
// page DovahHub should be checked against is a newer pushed release.
const path = require('path');
const vm = require('vm');
const { execFileSync } = require('child_process');
const PINNED = { DovahHeraldry: 'v0.4.39-beta', 'DovahHub Keepsakes': 'v0.1.19-beta', DovahStable: 'v0.3.35-beta' };
// The sibling checkouts: in DOVAH_SIBLINGS, or beside this one. One that isn't there, or lacks its pinned tag, skips
// this check with a message saying so.
const SIBLINGS = process.env.DOVAH_SIBLINGS || path.resolve(__dirname, '../..');
const sibling = name => path.join(SIBLINGS, name);
const git = (repo, args) => execFileSync('git', ['-C', sibling(repo)].concat(args), { encoding: 'utf8', maxBuffer: 64 * 1024 * 1024 });
const missing = Object.keys(PINNED).filter(repo => {
  try { git(repo, ['rev-parse', '--verify', '--quiet', PINNED[repo] + '^{commit}']); return false; } catch (e) { return true; }
});
if (missing.length) {
  const why = 'skipped: no ' + missing.map(r => r + ' checkout with tag ' + PINNED[r]).join(', ') + ' in ' + SIBLINGS + ' (set DOVAH_SIBLINGS to the folder that holds them)';
  console.log('SKIP integration-polish: ' + why);
  // The harness runs the function's text in the page, so the message goes in as a literal.
  module.exports = new Function('return async function () { return ' + JSON.stringify([why]) + '; }')();
  return;
}
const show = (repo, file) => git(repo, ['show', PINNED[repo] + ':' + file]);
function files(repo, directory) {
  const names = git(repo, ['ls-tree', '--name-only', PINNED[repo], directory + '/']).split('\n').filter(Boolean).map(n => path.posix.basename(n));
  const read = name => show(repo, directory + '/' + name);
  return { html: read('index.html'), css: names.filter(n => n.endsWith('.css')).map(name => ({ name, text: read(name) })),
    js: names.filter(n => n.endsWith('.js')).map(name => ({ name, text: read(name) })) };
}
// DovahHeraldry's generator, loaded as its tools/gallery/load.cjs does, from the same tag.
const H = (() => {
  delete globalThis.DovahHeraldry;
  for (const name of ['arms.js', 'blazon.js', 'charges.js', 'postures.js', 'achievement.js', 'draw.js']) {
    vm.runInThisContext(show('DovahHeraldry', 'reference/heraldry/' + name), { filename: name });
  }
  return globalThis.DovahHeraldry;
})();
const arms = Object.assign(H.blank(), { charge: 'dragon', chargeTincture: 'or' });
const fixtures = {
  heraldry: files('DovahHeraldry', 'Data/PrismaUI/views/DovahHub/modules/heraldry'),
  keepsakes: files('DovahHub Keepsakes', 'Data/PrismaUI/views/DovahHub/modules/keepsakes'),
  stable: files('DovahStable', 'Data/PrismaUI/views/DovahStable'),
  arms: { v: 2, shape: 'heater', field: { division: 'plain', tinctures: ['azure'], line: 'straight' },
    ordinaries: [], charges: [{ charge: 'dragon', tincture: 'or', count: 1, arrangement: 'single', place: 'field' }] },
  svg: H.render(arms)
};
module.exports = new Function('return async function () { const fixtures = ' + JSON.stringify(fixtures) + '; return await (' + check.toString() + ')(fixtures); }')();

async function check(fixtures) {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error(message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async predicate => { for (let i = 0; i < 100; ++i) { if (predicate()) return; await wait(30); } throw new Error('Timed out: ' + predicate); };
  const show = route => document.querySelector('[data-route="' + route + '"]').click();
  const requests = [], loads = [], rects = [], calls = [];
  let autoArms = true, failModel = false;
  window.dovahhubGetArms = raw => {
    const request = JSON.parse(raw); requests.push(request);
    if (autoArms) setTimeout(() => window.dovahhubArmsReply(request.token, fixtures.svg), 10);
  };
  window.dovahhubLoadPersonPortrait = raw => loads.push(JSON.parse(raw));
  window.dovahhubSetPeopleRect = raw => rects.push(JSON.parse(raw));
  window.dovahhubSetPeopleCamera = () => {};
  window.dovahhubGetPeopleStatus = raw => setTimeout(() => window.dovahhubPeopleStatus({ generation: JSON.parse(raw).generation, status: failModel ? 'Failed' : 'Ready' }), 10);
  window.dovahhubModuleFiles = raw => {
    const id = JSON.parse(raw).module;
    setTimeout(() => window.dovahhubModuleFilesLoaded(id, fixtures[id]), 10);
  };
  const horse = { uuid: '1', refId: 0x123456, nearby: true, name: 'Pineblaze', sex: 'Mare', stage: 'Adult', ageDays: 100, coat: 'Chestnut', look: {}, state: 'Following', where: 'With you', active: true,
    external: true, stats: [], perks: [], log: [], tierName: 'Familiar', bond: 20, party: [], barding: { offered: false },
    values: { health: 300, stamina: 200, speed: 100, carry: 50, rideable: true }, saddlebagItems: 0, distanceKm: 0, generation: 1, perkChoices: 0, appraised: false };
  window.dovahhubModuleCall = raw => {
    const call = JSON.parse(raw), payload = call.payload || {};
    calls.push(call.module + ':' + call.request);
    let reply = {};
    if (call.module === 'heraldry') {
      if (call.request === 'party') reply = { party: [{ self: true, key: 'player', name: 'You' }].concat(Array.from({ length: 20 }, (_, i) => ({ key: 'Skyrim.esm|0x' + (1000 + i).toString(16), name: 'Follower ' + (i + 1) + ' Longname' }))) };
      if (call.request === 'state' || call.request === 'banner-mode') reply = { arms: fixtures.arms, svg: fixtures.svg, rule: true, language: 'en', mode: payload.mode || 'heraldic', blazon: 'Azure, a dragon Or', code: 'DH-test', problems: [] };
      if (call.request === 'render') reply = { svgs: (payload.specs || []).map(() => fixtures.svg), problems: [], more: false };
    }
    if (call.module === 'keepsakes') reply = { language: 'en', trophies: { enabled: true, items: [{ id: 'spider', title: 'Wounded Frostbite Spider', meta: 'Level 7', lines: ['A trophy'] }] } };
    if (call.module === 'stable') {
      if (call.request === 'settings') reply = { sLanguage: 'en' };
      if (call.request === 'roster') reply = { save: 'one', horses: [horse], gold: 500 };
      if (call.request === 'horse') reply = horse;
    }
    setTimeout(() => window.dovahhubModuleReply(call.token, reply), 10);
  };
  window.dovahhubSetModules(['heraldry', 'keepsakes', 'stable'], ['heraldry', 'keepsakes', 'stable'].map(id => ({ id, tab: id, version: '1', registered: true, settings: null })));
  await until(() => document.querySelectorAll('[data-dher-who]').length === 21);
  show('module-heraldry');
  await wait(200);
  const panel = document.querySelector('[data-route-panel="module-heraldry"]');
  const who = panel.querySelector('[data-dher="who"]'), mode = panel.querySelector('[data-dher="mode"]');
  verify(who.getBoundingClientRect().bottom <= mode.getBoundingClientRect().top, 'twenty followers stay above the arms/banner controls');
  verify(who.clientHeight < 150 && who.scrollHeight >= who.clientHeight, 'the follower selector has bounded height and its own scrolling');
  verify(panel.scrollWidth <= panel.clientWidth + 2, 'twenty followers cause no horizontal overflow');
  panel.querySelectorAll('[data-dher-who]')[20].click();
  await wait(200);
  const difference = panel.querySelector('[data-dher="difference"]');
  verify(!difference.hidden && difference.querySelectorAll('button').length === 6, 'follower arms offer all six inheritance choices');
  verify(difference.getBoundingClientRect().top >= who.getBoundingClientRect().bottom, 'inheritance choices are below the follower selector');
  panel.querySelector('[data-dher-who="player"]').click(); await wait(200);
  verify(difference.hidden, 'player arms hide follower inheritance choices');

  show('module-keepsakes');
  await until(() => document.querySelector('.dks__row'));
  const row = document.querySelector('.dks__row'), style = getComputedStyle(row);
  verify(style.backgroundColor === 'rgba(0, 0, 0, 0)' && style.color !== 'rgb(255, 255, 255)', 'Keepsakes uses a transparent row with readable themed text');
  row.click(); await wait(40);
  verify(document.querySelector('.dks__row').classList.contains('is-selected'), 'Keepsakes selection still opens its card');

  window.dovahhubSetCharacter({ available: true, name: 'Cerberus', level: 9 });
  show('character'); await wait(100);
  const playerArms = document.getElementById('character-arms');
  verify(!playerArms.hidden && playerArms.naturalWidth > 0, 'the Character page displays the player coat of arms');
  verify(playerArms.getBoundingClientRect().right > document.getElementById('character-name').getBoundingClientRect().right && playerArms.getBoundingClientRect().bottom <= document.getElementById('character-level-progress').getBoundingClientRect().top, 'Character arms sit to the right of the name and above level progress');
  window.dovahhubSetFamily({ available: true, epoch: 1, player: { name: 'Cerberus' }, members: [], providers: [] });
  show('family'); await wait(100);
  verify(!document.querySelector('.wf-coat-of-arms--family').hidden, 'Family displays the player coat of arms');
  window.dovahhubSetCompanions({ companions: [{ id: 'Skyrim.esm|000A2C94', refId: 0xA2C94, name: 'Lydia', race: 'Nord', loaded: false, following: true, equipment: [] }] });
  show('companions'); await wait(100);
  const companionArms = document.getElementById('companion-arms');
  verify(!companionArms.hidden && companionArms.getBoundingClientRect().left >= document.getElementById('companion-detail-name').getBoundingClientRect().right, 'Companions displays small arms to the right of the selected name');
  autoArms = false;
  window.dovahhubShowArms(companionArms, 100); const old = requests.at(-1).token;
  window.dovahhubShowArms(companionArms, 200); const current = requests.at(-1).token;
  window.dovahhubArmsReply(old, fixtures.svg);
  verify(companionArms.hidden, 'a late reply cannot show the previous follower arms');
  window.dovahhubArmsReply(current, '');
  verify(companionArms.hidden, 'no arms or no installed provider leaves no empty badge');
  window.dovahhubShowArms(companionArms, 200); const stale = requests.at(-1).token;
  window.dovahhubSaveChanging(); window.dovahhubArmsReply(stale, fixtures.svg);
  verify(playerArms.hidden && companionArms.hidden, 'changing saves clears arms and rejects outstanding replies');
  autoArms = true;

  show('module-stable'); await until(() => document.querySelector('[data-open="1"]'));
  document.querySelector('[data-open="1"]').click();
  await until(() => document.querySelector('.ds-horse-model.is-ready'));
  verify(loads.some(x => x.refId === horse.refId && x.mode === 'body'), 'Stable asks for the selected horse actual copied model');
  const frame = document.querySelector('.ds-horse-model');
  verify(getComputedStyle(frame.querySelector('.portrait')).visibility === 'hidden', 'the illustration hides only after the real model is Ready');
  show('module-heraldry'); await wait(60);
  verify(loads.at(-1).refId === 0 && !rects.at(-1).visible, 'leaving Stable releases its native model and cutout');
  failModel = true;
  show('module-stable'); await until(() => document.querySelector('.ds-horse-model:not(.is-loading)'));
  await wait(400);
  verify(!document.querySelector('.ds-horse-model').classList.contains('is-ready') && getComputedStyle(document.querySelector('.ds-horse-model .portrait')).visibility === 'visible', 'a failed native preview keeps the illustrated horse and closes the cutout');
  show('module-heraldry');

  // DHUB-139: an add-on's tab is only shown while DovahHub is on screen. Native says dovahhubClosed at every page load
  // while it's closed, and the last tab is put back then: the add-on hears nothing and asks nothing. The next open tells
  // it tabShown, and it asks for its data as it always has.
  const asked = id => calls.filter(c => c.startsWith(id + ':'));
  await wait(300);
  window.dovahhubClosed();
  calls.length = 0;
  show('module-keepsakes'); await wait(300);
  verify(!asked('keepsakes').length, 'closed: Keepsakes put on screen asks nothing (' + calls.join(', ') + ')');
  window.dovahhubOpening('');
  await until(() => asked('keepsakes').length);
  await until(() => document.querySelector('.dks__row'));
  verify(true, 'the open: Keepsakes hears tabShown and refreshes (' + asked('keepsakes').join(', ') + ')');
  window.dovahhubClosed();
  calls.length = 0;
  show('module-heraldry'); await wait(300);
  verify(!asked('heraldry').length, 'closed: Heraldry put on screen asks nothing (' + calls.join(', ') + ')');
  window.dovahhubOpening('');
  await until(() => calls.includes('heraldry:party') && calls.includes('heraldry:state'));
  await until(() => document.querySelectorAll('[data-dher-who]').length === 21);
  verify(true, 'the open: Heraldry hears tabShown and loads its party and arms (' + asked('heraldry').join(', ') + ')');
  return checks;
}
