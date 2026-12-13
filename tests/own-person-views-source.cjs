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
assert(/faulted = !GuardedPersonViewDraw\(&draw\);[\s\S]{0,400}if \(faulted\) \{\s*TurnOwnViewsOff\("a draw faulted"\);/.test(main), 'a fault turns the route off (once the slot is swapped back)');

// DHUB-226: portraits keep the same files: the frame route and the view route both end in SavePortraitPixels.
assert((main.match(/SavePortraitPixels\(/g) || []).length >= 3, 'one writer for both routes');

// DHUB-231: while a page pauses the game the preview plays the idle the live graph was playing. The graph is read once,
// under SEH, and baked into the view's own frames; only the copy's bones are written; [Preview] PausedIdle switches it.
assert(/hash = PV::MixValue\(hash, PersonIdleStep\(a_view\)\);/.test(main), 'the idle runs after the live bones are copied');
assert(/bool GuardedPersonIdlePick\(IdlePick\* a_pick\)\s*\{\s*__try \{/.test(main), 'the graph is read under SEH');
assert(/if \(!GuardedPersonIdlePick\(&pick\)\) \{[\s\S]{0,120}g_pausedIdleOff = true;/.test(main), 'a fault turns the idle off for the session');
assert(/ui->GameIsPaused\(\)/.test(main.slice(main.indexOf('std::uint64_t PersonIdleStep('))), 'it plays only while the game is paused');
const pick = main.slice(main.indexOf('void PickPersonIdleUnguarded('), main.indexOf('bool GuardedPersonIdlePick('));
assert(pick.length > 1000 && !/->local\s*=|local\.rotate\s*=|SetGraphVariable|NotifyAnimationGraph/.test(pick), 'reading the clip writes nothing to the live actor');
assert(/idle\.frames\.assign\(/.test(pick) && /SampleTracks\(plan\.SampleTime\(f\)/.test(pick), 'the clip is baked into the view\'s own frames');
const step = main.slice(main.indexOf('std::uint64_t PersonIdleStep('), main.indexOf('// ---- DHUB-225: the GPU work ----'));
assert(/IdleRotation\(idle\.targets\[k\]\)/.test(step) && /PI::ToMatrix\(q, idle\.flipped, rotation->entry\)/.test(step), 'only the copy\'s bones are posed');
assert(/key == "PausedIdle"/.test(main) && /<< "PausedIdle=" <</.test(main), 'the switch is read and written');
assert(/idle = PersonIdle\{\};\s*\}\s*\};/.test(main), 'the idle goes with the bones');

// DHUB-229: several people at once. A face slot is swapped into g_person for its load and its draw, the others hidden;
// faces are heads, GPU images only, and go with the views; the page's face call is in-game only.
assert(/class PersonSlotScope/.test(main) && /g_personSlots\[a_out\]\.person = std::move\(g_person\);/.test(main), 'a slot is swapped into g_person');
assert(/PersonSlotScope scope\(slot\);  \/\/ DHUB-229: this slot's person[\s\S]{0,120}HideOtherPeople\(slot\);\s*faulted = !GuardedPersonViewDraw\(&draw\);/.test(main), 'each draw shows its own person only');
assert(/HideOtherPeople\(0\);/.test(main), 'faces are hidden outside their own turn');
const refuse = main.slice(main.indexOf('std::string FaceRefusal('), main.indexOf('void ShowPersonFace('));
assert(/g_liveFacesSetting/.test(refuse) && /Host::Textures::Available/.test(refuse) && /an item preview is on screen/.test(refuse), 'a face needs GPU images, the switch on and no item on screen');
assert(/LoadPersonHead\(a_formId\);  \/\/ heads only/.test(main), 'faces are heads');
assert(/void CloseOwnViews\(std::string_view a_why\)\s*\{\s*ClearPersonFaces\(a_why\);/.test(main) && /void TurnOwnViewsOff[\s\S]{0,80}ClearPersonFaces\(a_why\);/.test(main), 'faces go with the views');
assert(/ClearPersonFaces\("an item preview replaces them"\);[^\n]*\n\s*manager->UnloadInventoryItem\(\);/.test(main), 'an item load lets the faces go first');
assert(/ClearFacesShowing\(a_formId\);/.test(main), 'one person is never in two slots');
assert(/const bool othersShown = OtherPeopleShown\(\);/.test(main), 'the carrier stays while another slot shows someone');
assert(/if \(g_personSlot == 0\) g_peopleNoHead/.test(main) && /g_faceStatus\[g_personSlot\]/.test(main), 'slot 0\'s polled status is never a face\'s');
assert(/"dovahhubSetPersonFace"/.test(read('src/WebAccess.cpp')), 'the face call is in-game only');
assert(/key == "LiveFaces"/.test(main) && /<< "LiveFaces=" <</.test(main), 'LiveFaces is read and written');
assert(/window\.dovahhubPersonFaceImage = function/.test(page) && /window\.dovahhubSetPersonFace\(key\)/.test(page), 'the page asks for faces and shows them');
assert(/setTimeout\(sendCompanionFaces, 0\);/.test(page), 'faces follow the tab');

console.log('PASS own person views: GPU images asked per open, own draw, no hole with an image, closed before hide, guarded draws, the paused idle on the copy only, faces in their own slots');
