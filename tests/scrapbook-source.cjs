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
assert(page.includes(String.raw`/^story-photos\/[0-9a-f]{16}-[0-9]+\.jpg$/`)&&!/innerHTML/.test(page));
assert(html.includes('id="story-photos"')&&xmake.includes("add_syslinks('windowscodecs', 'ole32', 'oleaut32')"));
console.log('PASS scrapbook source: big moments only, quiet-game guards, rate limit and watchdog, cursor-free depth-0 layer, two-frame copy, off-thread encode, unlocked callback, co-save and page wiring');
