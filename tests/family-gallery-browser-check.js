// node tests/module-host-browser-check.js --check tests/family-gallery-browser-check.js
// DHUB-110: the Family page's gallery (AddSection "familyGallery"), a block under the tree about nobody in particular:
// asked with no actor when the page opens, drawn as a shield per entry (the picture from GetArmsSvg by the shield's
// key), with the module's button sent back as "sectionAction" with that key; asked again after a press and when arms
// change; a module answering nothing shows nothing. Simulated native; never Skyrim proof.
// DHUB-204: with a module offering "familyGallery" (DovahHeraldry) the gallery is on the People > Arms tab and the
// Family tab has the tree to itself; without one the Arms tab is hidden and the gallery's home is under the tree.
// The Family header counts each noun in its own singular or plural ("1 spouse · 0 children").
module.exports = async function () {
  const checks = [], verify = (ok, message) => { if (!ok) throw new Error('FAILED: ' + message); checks.push(message); };
  const wait = ms => new Promise(resolve => setTimeout(resolve, ms));
  const until = async (predicate, what) => { for (let i = 0; i < 150; ++i) { if (predicate()) return; await wait(30); } throw new Error('Timed out: ' + what); };
  const svg = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 10 12"><path d="M0 0h10v6L5 12 0 6z" fill="#246"/></svg>';
  const asks = [], calls = [], arms = [];
  let given = false, quiet = false;
  const shields = () => [
    { key: 'player', name: 'Ysolde', caption: 'Me', blazon: 'Azure, a dragon displayed Or', action: 'edit', actionLabel: 'Edit their arms' },
    { key: 'Skyrim.esm|0xA2C94', name: 'Lydia', caption: 'Follower · bordure', blazon: 'Vert, a bear rampant argent, a bordure Or', action: 'edit', actionLabel: 'Edit their arms' }
  ].concat(given ? [{ key: 'Skyrim.esm|0x1A694', name: 'Aela', caption: 'Given arms', blazon: 'Gules, a wolf courant argent' }] : []);
  window.dovahhubModuleSections = raw => {
    const ask = JSON.parse(raw); asks.push(ask);
    // Native cleans the reply and sends blocks of shields (tests/module-registry.cpp covers CleanGallery).
    const blocks = ask.tab === 'familyGallery' && !quiet ? [{ module: 'heraldry', title: 'Arms of others', shields: shields() }] : [];
    setTimeout(() => window.dovahhubModuleSectionsReply(ask.token, ask.tab, blocks), 10);
  };
  window.dovahhubGetArms = raw => { const ask = JSON.parse(raw); arms.push(ask); setTimeout(() => window.dovahhubArmsReply(ask.token, svg), 5); };
  window.dovahhubModuleCall = raw => {
    const call = JSON.parse(raw); calls.push(call);
    setTimeout(() => window.dovahhubModuleReply(call.token, { message: 'Opening the Herald tab.' }), 10);
  };
  window.dovahhubFamilyGet = () => {};
  const gallery = document.getElementById('family-gallery');
  const armsTab = document.querySelector('.hearth-route-tab[data-route="arms"]');
  const familyTab = document.querySelector('.hearth-route-tab[data-route="family"]');
  const armsPage = document.querySelector('[data-route-panel="arms"]');
  const armsEmpty = document.getElementById('arms-empty');
  const underTree = () => gallery.closest('.wf-family-main') && gallery.previousElementSibling && gallery.previousElementSibling.id === 'family-tree';
  const heraldry = sections => [{ id: 'heraldry', tab: '', pageDir: '', version: '0.4.30', registered: true, pageOnly: false, sections: sections }];

  // Without DovahHeraldry: nothing changes. No Arms tab, the gallery's home under the tree, nothing asked.
  window.dovahhubSetModules([], []);
  verify(armsTab.hidden && underTree(), 'without a module offering the gallery: no Arms tab, and the gallery stays under the tree');
  familyTab.click();
  window.dovahhubSetFamily({ available: true, epoch: 6, player: { name: 'Ysolde' }, providers: [], members: [{ id: 1, actor: 0x13BAB, name: 'Ysolda', role: 'spouse', stage: 'adult', source: 'Marriage' }] });
  await wait(60);
  verify(gallery.hidden && !asks.some(a => a.tab === 'familyGallery' && a.token), 'and the Family page shows only the tree');
  const header = document.getElementById('family-count');
  verify(header.textContent === '1 spouse · 0 children', 'the Family header counts each noun in its own number: "' + header.textContent + '"');
  window.dovahhubSetFamily({ available: true, epoch: 6, player: { name: 'Ysolde' }, providers: [], members: [
    { id: 1, actor: 0x13BAB, name: 'Ysolda', role: 'spouse', stage: 'adult', source: 'Marriage' },
    { id: 2, actor: 0, name: 'Lucia', role: 'child', stage: 'child', source: 'Adoption' }] });
  verify(header.textContent === '1 spouse · 1 child', 'one child reads "1 child": "' + header.textContent + '"');
  window.dovahhubSetFamily({ available: true, epoch: 6, player: { name: 'Ysolde' }, providers: [], members: [
    { id: 2, actor: 0, name: 'Lucia', role: 'child', stage: 'child', source: 'Adoption' },
    { id: 3, actor: 0, name: 'Sofie', role: 'child', stage: 'child', source: 'Adoption' }] });
  verify(header.textContent === '0 spouses · 2 children', 'none and two read as plurals: "' + header.textContent + '"');

  // DovahHeraldry offers the gallery: the Arms tab shows, beside Family, and the gallery moves there.
  window.dovahhubSetModules(['heraldry'], heraldry({ family: 'Coat of arms', familyGallery: 'Arms of others' }));
  verify(!armsTab.hidden && armsTab.dataset.group === 'people' && armsTab.previousElementSibling === familyTab, 'with DovahHeraldry, an Arms tab under People, after Family');
  verify(armsTab.textContent.trim() === 'Arms', 'called "Arms"');
  verify(gallery.closest('[data-route-panel="arms"]') && !document.querySelector('[data-route-panel="family"] #family-gallery'), 'the gallery is on the Arms page, and the Family page has the tree to itself');
  familyTab.click();
  window.dovahhubSetFamily({ available: true, epoch: 6, player: { name: 'Ysolde' }, providers: [], members: [{ id: 1, actor: 0x13BAB, name: 'Ysolda', role: 'spouse', stage: 'adult', source: 'Marriage' }] });
  await wait(60);
  verify(!asks.some(a => a.tab === 'familyGallery'), 'opening Family no longer asks for the gallery');
  armsTab.click();
  verify(!armsPage.hidden, 'the Arms tab opens its page');

  await until(() => !gallery.hidden, 'the gallery');
  const galleryAsk = asks.find(a => a.tab === 'familyGallery');
  verify(galleryAsk && !('refId' in galleryAsk) && !('actor' in galleryAsk) && !('role' in galleryAsk), 'opening the Arms page asks for the gallery, about nobody in particular');
  verify(getComputedStyle(armsEmpty).display === 'none', 'with shields, no "Nothing here"');
  verify(gallery.querySelector('.hearth-detail-kicker').textContent === 'Arms of others', 'under the module\'s title');
  const tiles = () => Array.from(gallery.querySelectorAll('.wf-module-gallery__shield'));
  verify(tiles().length === 2 && tiles().map(t => t.querySelector('b').textContent).join() === 'Ysolde,Lydia', 'a shield per entry, in the module\'s order');
  verify(tiles()[1].textContent.includes('Follower · bordure') && tiles()[1].querySelector('.wf-module-gallery__blazon').getAttribute('title') === 'Vert, a bear rampant argent, a bordure Or', 'with its caption and blazon (the full blazon on hover)');
  await until(() => tiles().every(t => !t.querySelector('img').hidden), 'the pictures');
  verify(arms.some(a => a.player === true) && arms.some(a => a.key === 'Skyrim.esm|0xA2C94' && a.refId === 0 && a.view === 'shield'), 'each picture is asked by the shield\'s key (GetArmsSvg "shield"), the player\'s as "player"');
  verify(tiles()[1].querySelector('img').src.startsWith('data:image/svg+xml'), 'and drawn from the SVG');

  // A press: "sectionAction" with the shield's key; the message shows; the gallery is asked again.
  const before = asks.filter(a => a.tab === 'familyGallery').length;
  const lydiaEdit = tiles()[1].querySelector('button.wf-module-section-action');
  verify(lydiaEdit && lydiaEdit.textContent === 'Edit their arms', 'the module\'s button, with its label');
  lydiaEdit.click();
  await until(() => calls.length === 1, 'the action');
  verify(calls[0].module === 'heraldry' && calls[0].request === 'sectionAction' && calls[0].payload.tab === 'familyGallery' &&
         calls[0].payload.actor === 'Skyrim.esm|0xA2C94' && calls[0].payload.action === 'edit', 'a press sends "sectionAction" with the shield\'s key as the actor');
  await until(() => asks.filter(a => a.tab === 'familyGallery').length > before && gallery.querySelector('.hearth-detail-note'), 'asked again');
  verify(gallery.querySelector('.hearth-detail-note').textContent === 'Opening the Herald tab.' && tiles().length === 2, 'the gallery is asked again, with the module\'s message under it');

  // kMsgArmsChanged: someone just given arms appears without reopening the page.
  given = true;
  window.dovahhubFamilyGalleryRefresh();
  await until(() => tiles().length === 3, 'the new shield');
  verify(tiles()[2].querySelector('b').textContent === 'Aela' && !tiles()[2].querySelector('button'), 'arms changing asks again; a shield without an action has no button');

  // A module answering nothing: the block goes.
  quiet = true;
  window.dovahhubFamilyGalleryRefresh();
  await until(() => gallery.hidden, 'nothing');
  verify(gallery.hidden && !gallery.children.length, 'a module answering nothing shows nothing');
  verify(getComputedStyle(armsEmpty).display !== 'none' && armsEmpty.textContent === 'Nothing here', 'and the Arms page says "Nothing here"');

  // Away from the Arms page, arms changing asks nothing.
  quiet = false;
  document.querySelector('.hearth-route-tab[data-route="settings"]').click();
  const away = asks.length;
  window.dovahhubFamilyGalleryRefresh();
  await wait(100);
  verify(asks.length === away, 'off the Arms page, nothing is asked');

  // DovahHeraldry gone (or no longer offering the gallery) while Arms is open: the tab goes, Family opens, and the
  // gallery is back under the tree.
  armsTab.click();
  window.dovahhubSetModules(['heraldry'], heraldry({ family: 'Coat of arms' }));
  verify(armsTab.hidden && familyTab.classList.contains('is-active') && armsPage.hidden, 'the Arms tab hides and Family opens when no module offers the gallery');
  verify(underTree(), 'and the gallery is back under the tree');
  window.dovahhubSetModules([], []);
  return checks;
};
