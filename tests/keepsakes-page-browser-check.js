// node tests/module-host-browser-check.js --check tests/keepsakes-page-browser-check.js
// DHUB-68: another mod's keepsakes (AddLibraryEntry) show on the Library's Keepsakes shelf, which stays
// hidden without any; opening one opens that mod's tab and asks it for the entry ("libraryOpen"). People asks
// modules for their section on the selected person. Simulated native only.
// DHUB-207: keepsakes of an add-on that isn't registered (removed after a beta) show no rows and no shelf; the
// records stay, and registering the add-on again brings them back.
module.exports = async function () {
  const checks = [], check = (ok, label) => { if (!ok) throw Error(label); checks.push(label); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const calls = [], asks = [];
  window.dovahhubModuleCall = raw => { const c = JSON.parse(raw); calls.push(c); setTimeout(() => window.dovahhubModuleReply(c.token, {}), 5); };
  window.dovahhubModuleSections = raw => asks.push(JSON.parse(raw));
  window.dovahhubModuleFiles = raw => { const id = JSON.parse(raw).module; setTimeout(() => window.dovahhubModuleFilesLoaded(id, { html: '<p>' + id + '</p>', css: [], js: [] }), 5); };
  window.dovahhubLibraryAction = () => {};
  await DovahHubI18n.setLanguage('en', false);
  window.dovahhubSetModules(['keepsakes'], [{ id: 'keepsakes', tab: 'DovahHub Keepsakes', version: '1', registered: true, settings: null, sections: { people: 'Letters' } }]);
  await wait(80);
  const shelf = document.getElementById('library-keepsakes');
  window.dovahhubSetLibrary({ books: [{ formId: '1', name: 'The Lusty Argonian Maid', category: 'Books', skill: '', source: 'Skyrim.esm', museum: null }] });
  check(shelf.hidden, 'no keepsakes: no shelf');
  window.dovahhubSetLibrary({ books: [{ formId: '1', name: 'The Lusty Argonian Maid', category: 'Books', skill: '', source: 'Skyrim.esm', museum: null }],
    keepsakes: [{ module: 'keepsakes', key: 'letter:417', title: 'A letter from Ysolda', kind: 'letter', days: 40.1 }] });
  check(!shelf.hidden && shelf.querySelector('[data-count-for="Keepsakes"]').textContent === '1', 'the shelf shows with its count');
  document.querySelector('.hearth-route-tab[data-route="library"]').click();
  shelf.click();
  await wait(50);
  const row = document.querySelector('#library-list .hearth-list-row');
  check(row && /A letter from Ysolda/.test(row.textContent) && /Letter/.test(row.textContent) && /DovahHub Keepsakes/.test(row.textContent), 'the entry, its kind and its mod: ' + (row && row.textContent));
  check(/Opens on the DovahHub Keepsakes tab\./.test(document.getElementById('library-text').textContent), 'its text says where it opens');
  row.click();
  await wait(80);
  const open = calls.find(c => c.module === 'keepsakes' && c.request === 'libraryOpen');
  const payload = open ? (typeof open.payload === 'string' ? JSON.parse(open.payload) : open.payload) : {};
  check(!!open && payload.key === 'letter:417' && payload.language === 'en', 'opening asks the mod for that entry: ' + JSON.stringify(payload));
  check(document.querySelector('.hearth-route-tab[data-route="module-keepsakes"]').classList.contains('is-active'), 'and opens its tab');
  await DovahHubI18n.setLanguage('fr', false);
  document.querySelector('.hearth-route-tab[data-route="library"]').click();
  await wait(50);
  check(/Lettre/.test(document.querySelector('#library-list').textContent), 'the kind in French');
  await DovahHubI18n.setLanguage('en', false);
  // People sections.
  window.dovahhubSetPeople({ people: [{ id: 'Skyrim.esm|00013BBF', refId: 0x13BBF, name: 'Ysolda', race: 'Nord', level: 10, relationship: 'Friend', loaded: false }] });
  document.querySelector('.hearth-route-tab[data-route="people"]').click();
  await wait(150);
  const ask = asks.find(a => a.tab === 'people');
  check(!!ask && ask.refId === 0x13BBF, 'People asks for the mods\' section on the selected person: ' + JSON.stringify(asks));

  // DHUB-207: the add-on removed. Native still sends its keepsakes (the co-save keeps them).
  const library = { books: [{ formId: '1', name: 'The Lusty Argonian Maid', category: 'Books', skill: '', source: 'Skyrim.esm', museum: null }],
    keepsakes: [{ module: 'keepsakes', key: 'letter:417', title: 'A letter from Ysolda', kind: 'letter', days: 40.1 }] };
  window.dovahhubSetModules([], []);
  window.dovahhubSetLibrary(library);
  document.querySelector('.hearth-route-tab[data-route="library"]').click();
  await wait(50);
  const listText = () => document.querySelector('#library-list').textContent;
  check(shelf.hidden && !/A letter from Ysolda/.test(listText()) && /Lusty Argonian Maid/.test(listText()), 'add-on not registered: no Keepsakes shelf and no rows, the books still there');
  window.dovahhubSetModules(['keepsakes'], [{ id: 'keepsakes', tab: 'DovahHub Keepsakes', version: '1', registered: true, settings: null, sections: { people: 'Letters' } }]);
  await wait(50);
  check(!shelf.hidden && /A letter from Ysolda/.test(listText()), 'registering it again brings the shelf and its rows back, with no new library send');
  window.dovahhubSetModules([], []);
  await wait(50);
  check(shelf.hidden && !/A letter from Ysolda/.test(listText()), 'and removing it hides them again');
  return checks;
};
