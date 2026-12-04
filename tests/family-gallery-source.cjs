// DHUB-110: the Family page's gallery (DHR-FAMILY-GALLERY-HOOK.md). AddSection takes "familyGallery", asked on the
// game thread with no actor, its reply cleaned by Modules::CleanGallery (tests/module-registry.cpp covers the rules);
// each shield's picture is DovahHeraldry's GetArmsSvg by the shield's key; a press goes back as "sectionAction" with
// that key; kMsgArmsChanged asks again. Appended to DovahHub_API.h only. tests/family-gallery-browser-check.js covers
// the page.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const registry = read('src/ModuleRegistry.h'), host = read('src/ModuleHost.cpp'), api = read('src/api/DovahHub_API.h');
const surface = read('src/hub/PersonSurface.inc'), main = read('src/main.cpp');
const family = read('web/family.js'), modules = read('web/modules.js'), heraldry = read('web/heraldry.js'), page = read('web/index.html');

assert(/kSectionTabs\[\] = \{ "companions", "character", "bestiary", "people", "family", "now", "ledger", "familyGallery" \};/.test(registry), '"familyGallery" appended to the section tabs');
assert(/\} else if \(tab == "familyGallery"\) \{\s*\/\/ DHUB-110: a block about nobody in particular, so no "actor"\.\s*\} else \{/.test(host), 'asked with no actor');
assert(host.includes('Later([tab, token, refId, name, race, raceKey, role]() {'), 'on the game thread, as the other section tabs');
assert(/if \(gallery\) \{[\s\S]{0,300}Modules::CleanGallery\(/.test(host) && host.includes('{ "shields", std::move(shields) }'), 'the reply cleaned into shields');
assert(/auto armsKey = ExtractJsonStringField\(a_payload, "key"\);\s*if \(!DovahHub::Modules::IsArmsKey\(armsKey\)\) armsKey\.clear\(\);/.test(surface) &&
       surface.includes('!armsKey.empty() ? armsKey :'), 'a shield\'s picture is asked by its key, checked first');
assert(main.includes('window.dovahhubFamilyGalleryRefresh && window.dovahhubFamilyGalleryRefresh();'), 'kMsgArmsChanged asks for the gallery again');
// The page.
assert(page.includes('<div class="wf-module-sections wf-family-gallery" id="family-gallery" data-module-sections="familyGallery" hidden></div>'), 'a block under the tree');
assert(family.includes("window.dovahhubFamilyEnter = function () { call('dovahhubFamilyGet'); if (galleryPage() === route) askGallery(); };") &&
       family.includes('window.dovahhubArmsEnter = function () { if (galleryPage() !== route) askGallery(); };') &&
       family.includes('const page = galleryPage(); if (page && !page.hidden) askGallery();'), 'asked when the page holding it opens, and when arms change while it shows');
// DHUB-204: the People > Arms tab, shown and given the gallery only when a module offers "familyGallery".
assert(page.includes('data-route="arms" role="tab" aria-selected="false" id="arms-tab" hidden>') && page.includes('<section class="hearth-panel wf-arms-main" id="arms-main"'), 'an Arms tab and page, hidden by default');
assert(page.includes("if (route === 'arms' && typeof window.dovahhubArmsEnter === 'function') window.dovahhubArmsEnter();"), 'opening Arms asks for the gallery');
assert(/function placeFamilyGallery\(\) \{[\s\S]{0,700}entry\.info\.sections && entry\.info\.sections\.familyGallery/.test(modules) &&
       /renderSettings\(\);\s*placeFamilyGallery\(\);/.test(modules), 'placed when the registered modules arrive, by whether one offers "familyGallery"');
assert(modules.includes("entry.api.call('sectionAction', { tab: String(tab), actor: shield.key, action: String(shield.action) })"), 'a press: sectionAction with the shield\'s key');
assert(modules.includes('if (window.dovahhubShowArms) window.dovahhubShowArms(arms, shield.key);') && /byKey \? \{ token: token, player: false, refId: 0, key: key, view: 'shield' \}/.test(heraldry), 'pictures from GetArmsSvg by key');
// Appended: the constant after every older one, documented with it.
const at = api.indexOf('inline constexpr std::uint32_t kHostWithFamilyGallery = 9900;');
assert(at > api.indexOf('inline constexpr std::uint32_t kHostWithAtlas = 9900;') && api.indexOf('kHostWithAtlas = 9900;') > 0, 'kHostWithFamilyGallery appended after kHostWithAtlas');
assert(api.slice(api.indexOf('kHostWithAtlas = 9900;'), at).includes('{"tab":"familyGallery","language":"en"}'), 'documented with the constant');
console.log('PASS family gallery: "familyGallery" asked with no actor on the game thread, on the Arms tab when offered (DHUB-204), shields cleaned, pictures by key, presses as sectionAction, asked again on kMsgArmsChanged, appended to the header');
