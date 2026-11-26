// DHUB-75: what a paired browser can call through web access. Every page listener DovahHub registers is either
// in-game only (WebAccess.cpp's kInGameOnly) or on the list below of calls a browser may make. A new listener fails
// this test until it is put on one or the other, so nothing reaches browsers by accident. Anything that builds, draws
// or captures a preview, or runs the self-test, must be in-game only: by its name, and by what its handler calls.
const fs = require('node:fs'), assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const main = read('src/main.cpp'), web = read('src/WebAccess.cpp');

// Every listener: the page-listener table, and the ones registered one by one.
const tableEnd = main.indexOf('for (const auto& [name, callback] : pageListeners)');
const table = main.slice(main.indexOf('pageListeners[] = {'), tableEnd);
assert(table.length > 1000, 'the page-listener table');
const listeners = new Map([...table.matchAll(/\{\s*"(dovahhub\w+)",\s*([\w:]+|\[)/g)].map(m => [m[1], m[2]]));
for (const m of main.matchAll(/RegisterListener\(\s*g_view,\s*"(dovahhub\w+)",\s*(\w+)\)/g)) listeners.set(m[1], m[2]);
assert(!/RegisterListener\(\s*g_view,\s*[^"\s]/.test(main.replace('RegisterListener(g_view, name, callback)', '')), 'no listener registered by a name this test can\'t read');

const set = web.slice(web.indexOf('kInGameOnly = {'), web.indexOf('};', web.indexOf('kInGameOnly = {')));
const inGameOnly = new Set([...set.matchAll(/"(dovahhub\w+)"/g)].map(m => m[1]));
for (const name of inGameOnly) assert(listeners.has(name), name + ' is in-game only but not registered (a typo would leave the real one open)');

// The calls a browser may make. Reading pages, settings, wardrobe, inventory and the module relay; nothing that
// draws in the game's 3D view or starts a test.
const BROWSER = [
  'dovahhubAtlasChange', 'dovahhubAtlasGet', 'dovahhubCharge', 'dovahhubFamilyChange', 'dovahhubFamilyGet', 'dovahhubFamilySearch', 'dovahhubGetArms', 'dovahhubGetHomes',
  'dovahhubGetImage', 'dovahhubGetMods', 'dovahhubGetMuseum', 'dovahhubGetOBodyPreset', 'dovahhubGetStats', 'dovahhubGetStory',
  'dovahhubGetTalk', 'dovahhubGetTogether', 'dovahhubHomesAction', 'dovahhubImportLegacyChoices', 'dovahhubInventoryAction',
  'dovahhubItemDetail', 'dovahhubItemIcon', 'dovahhubKeyOwner', 'dovahhubLedgerChange', 'dovahhubLedgerGet', 'dovahhubLibraryAction', 'dovahhubLoadoutChange', 'dovahhubLoadoutsGet', 'dovahhubLog', 'dovahhubMagicAction', 'dovahhubMarkPortraitsKnown',
  'dovahhubModuleCall', 'dovahhubModuleFiles', 'dovahhubModuleSections', 'dovahhubMuseumPage', 'dovahhubPingNative',
  'dovahhubPlayerOutfitChange', 'dovahhubPlayerOutfitsGet', 'dovahhubRemoteAction', 'dovahhubRemovePortrait', 'dovahhubSaveSettings', 'dovahhubSetAlchemyProbe',
  'dovahhubSetAlchemyScreen', 'dovahhubSetAutoPortraits', 'dovahhubSetBarterTest', 'dovahhubSetContainerTest', 'dovahhubSetCraftingTakeover',
  'dovahhubSetCustomRanks', 'dovahhubSetEnchantTest', 'dovahhubSetGiftTest', 'dovahhubSetHideEncounterCounts', 'dovahhubSetImproveTest',
  'dovahhubSetLanguage', 'dovahhubSetMuseumMarkers', 'dovahhubSetMuseumTab', 'dovahhubSetNativeItem3D', 'dovahhubSetNote',
  'dovahhubSetOStimEncounters', 'dovahhubSetPersonPrefs', 'dovahhubSetRelationshipsLayout', 'dovahhubSetTheme', 'dovahhubStoryAction',
  'dovahhubWardrobeAssign', 'dovahhubWardrobeDelete', 'dovahhubWardrobeGet', 'dovahhubWardrobeHair', 'dovahhubWardrobeSave',
  'dovahhubWardrobeSearch', 'dovahhubWardrobeSituation', 'dovahhubWardrobeWig',
  // DHUB-116 to DHUB-120: changes like the others, so a phone needs its Actions on.
  'dovahhubWardrobeMovable', 'dovahhubWardrobeMove', 'dovahhubWardrobeRandom', 'dovahhubWardrobeReroll', 'dovahhubWardrobeRestore',
  'dovahhubWardrobeSaveWorn', 'dovahhubWardrobeSettings', 'dovahhubWheelEdit', 'dovahhubWheelGet',
  // DHUB-125: reading someone's stock and Find Item are reads; tracking and the inventories setting are changes.
  'dovahhubGetPersonGoods', 'dovahhubFindItem', 'dovahhubTrackPerson', 'dovahhubSetPeopleInventories',
];
// DHUB-174: the DovahMenu text changes DovahMenu's own list, so it's the game page's only.
assert(inGameOnly.has('dovahhubMenuText'), 'the DovahMenu text is in-game only');
const reachable = [...listeners.keys()].filter(name => !inGameOnly.has(name)).sort();
assert.deepEqual(reachable, [...BROWSER].sort(), 'every listener is in-game only or on the browser list; put a new one on one of them');
for (const name of BROWSER) assert(!inGameOnly.has(name), name + ' is on both lists');

// Previews, captures and the self-test: in-game only, by name ...
for (const name of listeners.keys()) {
  if (/Preview|Capture|SelfTest|Portrait3D|PeopleRect|PeopleCamera|Cutout|Item3DBox|Item3DPose|RotateItem3D/.test(name)) assert(inGameOnly.has(name), name + ' must be in-game only');
}
for (const name of ['dovahhubRequestModulePreview', 'dovahhubLoadModulePreview', 'dovahhubCaptureModulePreview', 'dovahhubSelfTestRun', 'dovahhubSelfTestPage',
                    'dovahhubLoadPersonPortrait', 'dovahhubLoadPreviewModel', 'dovahhubSavePersonPortrait', 'dovahhubSetCompanionHud']) {
  assert(inGameOnly.has(name), name + ' is in-game only');
}
// ... and by what the handler calls (a call renamed later is still caught).
const RISKY = /\b(RequestModulePreview|LoadModuleRecordCopy|CaptureModulePreview|ShowModulePreview|BeginPerson|RemovePerson|LoadPersonBody|LoadPersonHead|LoadLivePersonHead|SelfTestHost|SelfTestChecks|g_portraitRequest)\b/;
const body = (fn) => {
  const at = main.indexOf('    void ' + fn + '(const char*');
  if (at < 0) return '';
  let depth = 0, k = main.indexOf('{', at);
  const start = k;
  for (; k < main.length; ++k) { if (main[k] === '{') depth++; else if (main[k] === '}' && --depth === 0) break; }
  return main.slice(start, k);
};
for (const [name, fn] of listeners) {
  if (inGameOnly.has(name)) continue;
  const hit = body(fn).match(RISKY);
  assert(!hit, name + ' (' + fn + ') calls ' + (hit && hit[1]) + ' but a browser can reach it');
}
console.log('PASS web access: ' + listeners.size + ' page listeners, ' + inGameOnly.size + ' in-game only, ' + reachable.length +
            ' a browser may call; previews, captures and the self-test are in-game only');
