// DHUB-222: how the own person views are wired (hub/PersonViews.inc, PreviewViews.h). The person is drawn into DovahHub's
// own texture and shown as a Magelight GPU image; the hole under the page is the fallback, decided each time a preview
// starts. Every view closes before its page hides, on a load and on a new game, and a fault turns the route off.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const main = read('src/main.cpp'), host = read('src/host/MagelightView.cpp'), page = require('./lib/source.cjs').readPage().replace(/\r\n/g, '\n');

// DHUB-224: asked when a page opens and when a preview starts, never once at kInputLoaded; the start-up line says so.
assert(host.includes('UI host is {} (GPU images are checked each time a page opens)'), 'the start-up line no longer guesses');
assert(!/GPU off/.test(host), 'no "GPU off" guess at start-up');
assert(/IsGpuAccelerated\(\)[\s\S]{0,200}QueryCapability\("textureImage"\) != 1/.test(host), 'GPU images need a GPU page and the textureImage capability');
assert(/g_openFirst = a_first;\s*Host::Textures::Available\("DovahHub opens"\);/.test(main), 'asked at every open');
assert(/g_ownViewsSetting\.load\(\) && !g_ownViewsOff\.load\(\) && Host::Textures::Available\("a person preview starts"/.test(main), 'and again when a preview starts');

// DHUB-225: the carrier menu draws the views instead of rendering under the page; copies are let go after the draw.
assert(/if \(PersonViewsOwnFrame\(\)\) \{\s*DrawPersonViews\(\*manager\);/.test(main), 'PostDisplay draws the own views');
assert(main.indexOf('DrawPersonViews(*manager);') < main.indexOf('RequestCopyReleases();  // DHUB-228'), 'releases are asked for after the draw');
assert(main.includes('std::array<PersonView, PV::kMaxViews> g_personViews;'), 'at most kMaxViews views');

// The page: a GPU image replaces the hole, never both.
assert(page.includes('peopleHoleOn = shown && !personImage.gpu;'), 'no hole for a person drawn into a GPU image');
assert(/window\.dovahhubPersonImage = function/.test(page), 'native can hand the page its image');

// DHUB-228: closed before the page hides, on a load and on a new game; the view ends before its person goes.
for (const why of ['DovahHub closes', "DovahHub's page didn't get focus", 'a save is loading', 'a new game starts']) {
  assert(main.includes('CloseOwnViews("' + why + '")'), 'views close: ' + why);
}
assert(/void RemovePerson[\s\S]{0,400}PersonViewEnd\(\);/.test(main), 'the view stops before its person goes');
// SEH around the draw; a fault turns the route off for the session and falls back to the hole.
assert(/bool GuardedPersonViewDraw\(ViewDraw\* a_draw\)\s*\{\s*__try \{/.test(main), 'the draw is guarded');
assert(/if \(!GuardedPersonViewDraw\(&draw\)\) \{[\s\S]{0,200}TurnOwnViewsOff\("a draw faulted"\);/.test(main), 'a fault turns the route off');

// DHUB-226: portraits keep the same files: the frame route and the view route both end in SavePortraitPixels.
assert((main.match(/SavePortraitPixels\(/g) || []).length >= 3, 'one writer for both routes');

console.log('PASS own person views: GPU images asked per open, own draw, no hole with an image, closed before hide, guarded draws');
