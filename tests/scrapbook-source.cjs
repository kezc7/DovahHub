// Scrapbook: wiring and safety checks on the real sources.
const fs=require('node:fs'),assert=require('node:assert/strict');
const native=fs.readFileSync('src/Scrapbook.cpp','utf8'),bio=fs.readFileSync('src/Biography.cpp','utf8'),main=require('./lib/source.cjs').readSource('src/main.cpp');
const page=fs.readFileSync('web/story.js','utf8'),html=fs.readFileSync('web/index.html','utf8'),xmake=fs.readFileSync('xmake.lua','utf8');
// Only the big moments; one at a time; never while paused, loading, in dialogue or with DovahHub open.
assert(native.includes('kind == "dragon" || kind == "quest-complete" || kind == "discovery" || kind == "level"'));
for(const guard of ['GameIsPaused()','LoadingMenu::MENU_NAME','DialogueMenu::MENU_NAME','MainMenu::MENU_NAME','helpers.busy()'])assert(native.includes(guard),guard);
assert(native.includes('std::chrono::seconds(20)')&&native.includes('> 5000'));
// The snapshot layer never pauses or takes input, and sits under the HUD.
assert(native.includes('depthPriority = 0;')&&native.includes('inputContext = Context::kNone;')&&!/kPausesGame|kUsesCursor/.test(native));
// Copy on one frame, read on the next; encode off the game's threads.
// DHUB-179: the phase shares one word with its arming count, so a stale callback can't move a newer shot on.
assert(native.includes('phaseWord.compare_exchange_strong(armed, (word & ~std::uint64_t{ 3 }) | Copied)')&&!/Attempt[^]*staging->Release[^]*void Later/.test(native)&&native.includes('DovahHub::PostDiskWork([frame = std::move(frame), taken]()'));  // DHUB-193
// Your Story calls out after its lock is released.
assert(bio.includes('if (id && recorded) recorded(id,photo ? std::string("module-photo") : kind);  // outside the lock'));
// Co-save and page wiring.
for(const call of ['DovahHub::Scrapbook::Save(a_intfc)','DovahHub::Scrapbook::Load(a_intfc, version, length)','DovahHub::Scrapbook::Revert()','DovahHub::Scrapbook::Decorate(result)','DovahHub::Biography::OnRecorded('])assert(main.includes(call),call);
// DHUB-247: each capture has a name of its own (an event id repeats in another timeline from an older save); the
// page shows the older names too, and a picture written after the save changed doesn't stay behind.
const photoName=String.raw`/^story-photos\/[0-9a-f]{16}-[0-9]+(-[0-9a-f]{8})?\.jpg$/`;
assert(page.split(photoName).length===3&&!/innerHTML/.test(page),'both photo checks in story.js take the new and the older names');
const shown=new RegExp(photoName.slice(1,-1));
for(const ok of ['story-photos/0123456789abcdef-4.jpg','story-photos/0123456789abcdef-4-0a1b2c3d.jpg'])assert(shown.test(ok),ok);
for(const bad of ['story-photos/0123456789abcdef-4-0a1b2c3.jpg','story-photos/0123456789abcdef-4-x.jpg','story-photos/../a.jpg'])assert(!shown.test(bad),bad);
assert(native.includes('file = std::format("{}-{}-{:08x}.jpg", token, eventId, random());'),'a capture name of its own');
assert(/if \(taken\.epoch != epoch\.load\(\)\) \{[^}]*std::filesystem::remove\(helpers\.folder\(\) \/ kFolder \/ taken\.file, gone\);/.test(native),'a picture written after the save changed is removed');
assert(html.includes('id="story-photos"')&&xmake.includes("add_syslinks('windowscodecs', 'ole32', 'oleaut32')"));
console.log('PASS scrapbook source: big moments only, quiet-game guards, rate limit and watchdog, cursor-free depth-0 layer, two-frame copy, off-thread encode, unlocked callback, co-save and page wiring');
// DHUB-275: a co-save record that fails part-way changes nothing: it is read into locals and kept only once whole.
{
  const src = require('node:fs').readFileSync('src/Scrapbook.cpp', 'utf8').replace(/\r\n/g, '\n');
  const load = src.slice(src.indexOf('void Load(SKSE::SerializationInterface* intfc'), src.indexOf('std::string PlaythroughToken()'));
  const tryBody = load.slice(load.indexOf('try {'), load.indexOf('} catch (const std::exception&) {'));
  const keep = tryBody.indexOf('token = std::move(readToken);');
  assert(keep > tryBody.indexOf('readPhotos[std::stoull(id)] = name;') && tryBody.includes('photos = std::move(readPhotos);') && tryBody.includes('enabled = readEnabled;'), 'kept after the whole record has read');
  assert(!/^\s*(token|enabled|photos\[)/m.test(tryBody.slice(0, keep)), 'nothing kept before then');
  assert(!load.slice(load.indexOf('} catch (const std::exception&) {')).includes('photos.clear()'), 'a bad record leaves what was there');
  console.log('PASS scrapbook: a bad co-save record changes nothing');
}
