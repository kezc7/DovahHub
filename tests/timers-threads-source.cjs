// DHUB-193: waits go on the one timer thread (Timer.h), disk and image work on shared bounded workers, and no detached
// thread is started for a sleep or a write. The threads left are listed here with why, so a new one fails this test.
const assert = require('node:assert');
const fs = require('node:fs');
const read = file => fs.readFileSync(file, 'utf8').replace(/\r\n/g, '\n');

const gt = read('src/GameThread.h');
assert(/inline Timer::Id After\([\s\S]{0,600}return Timer::Shared\(\)\.After\(delay, \[work = std::move\(a_work\), a_fallback, a_where\]\(\) \{ Defer\(work, a_fallback, a_where\); \}/.test(gt), 'After waits on the timer, then queues to the game thread');
assert(gt.includes('inline bool Cancel(Timer::Id a_id) { return Timer::Shared().Cancel(a_id); }'), 'a wait can be cancelled');
assert(!/std::thread/.test(gt.replace(/#include <thread>/, '')), 'GameThread.h starts no thread');

// The threads DovahHub still starts, each for a reason a timer or a queue can't serve.
const allowed = {
  'src/Timer.h': 1,                // the timer itself
  'src/WorkQueue.h': 1,            // the queue's workers
  'src/hub/Gifts.inc': 1,          // the gamepad feed: XInput read every 16 ms for the whole session
  'src/PadChords.cpp': 1,          // DHUB-254: the pad combos read from XInput every 50 ms for the whole session (empty slots every
                                   // 2 s), as DovahPad's safety switch reads Start + Back; it only reads and posts to the pump
  'src/FreezeProbes.cpp': 1,       // the lock watch: samples a game lock, so it must not wait behind other work
  'src/hub/Notes.inc': 1,          // the portrait file dialog: a modal COM dialog needs its own apartment thread
  'src/SelfTestChecks.cpp': 2,     // the self-test proves work from other threads reaches the game thread
  'src/WebAccess.cpp': 5,          // the web server, its dispatcher and its shutdown (DHUB-184 left these by design)
  'src/features/menu/Input.cpp': 1, // DHUB-214: the list's input clock, as DovahMenu shipped it (DMN-54): sleeps until woken, queues one
                                    // game-thread tick at a time, and stops once a tick finds nothing pending
  // DHUB-215: Heraldry's two, as DovahHeraldry shipped them and the merge design lists them; started only while it runs
  'src/features/heraldry/Textures.cpp': 1, // the texture worker: draws and writes each DDS off the game thread, one at a time,
                                           // for the life of the session (DovahHub's WorkQueue would share its disk workers)
  'src/features/heraldry/Packs.cpp': 1,    // the pack reader: reads the Charges folder once at the start, then ends
  // DHUB-217: Keepsakes', as DovahHub Keepsakes shipped them; started only while it runs. Its sleeping loops and its
  // waits went to the shared timer (below); these are its picture work, one job each, as the player asks for it
  'src/features/keepsakes/Textures.cpp': 1,    // the texture worker: draws and writes each DDS off the game thread, as Heraldry's
  'src/features/keepsakes/Frames.cpp': 1,      // a portrait ordered: reads and inks DovahHub's picture of the sitter, then ends
  'src/features/keepsakes/Posters.cpp': 1,     // a poster made: reads and inks DovahHub's picture of the face, then ends
  'src/features/keepsakes/PosterWalls.cpp': 1, // a poster kept: draws it again as the tab's PNG and writes it, then ends
};
for (const file of fs.readdirSync('src', { recursive: true }).map(f => 'src/' + f.replace(/\\/g, '/'))) {
  if (!/\.(cpp|h|inc)$/.test(file) || file.includes('third_party') || file.startsWith('src/api/')) continue;
  const count = (read(file).match(/std::thread\(/g) || []).length;
  assert.strictEqual(count, allowed[file] || 0, file + ' starts ' + count + ' thread(s); use GameThread::After, Timer::Shared() or a WorkQueue, or say here why not');
}

// DHUB-217: Keepsakes' polls and waits are on the shared timer, not threads of their own
for (const [file, period, what] of [['Bounties', 'seconds(10)', 'the bounty poll'], ['Notice', 'seconds(5)', 'the notice'], ['PosterWalls', 'seconds(5)', 'the poster walls'],
  ['Placement', 'milliseconds(100)', 'placing']])
  assert(read('src/features/keepsakes/' + file + '.cpp').includes(`DovahHub::Timer::Shared().Every(std::chrono::${period}, `) &&
         read('src/features/keepsakes/' + file + '.cpp').includes(`LogName("Keepsakes: ${what}")`), 'Keepsakes\' ' + what + ' beats on the timer');
assert(read('src/features/keepsakes/Letters.cpp').includes('DovahHub::Timer::Shared().Every(std::chrono::seconds(10), detail::Timer'), 'and the letters\' day');
assert(read('src/features/keepsakes/GameThread.cpp').includes('DovahHub::Timer::Shared().After(a_delay, '), 'Keepsakes\' waits are the timer\'s');
assert(!/sleep_for/.test(read('src/features/keepsakes/SelfTest.cpp')), 'the self-test waits with them');

// The sleeps that became timers.
const wardrobe = read('src/hub/Wardrobe.inc');
assert(/DovahHub::Timer::Shared\(\)\.Every\(std::chrono::milliseconds\(300\), \[\]\(\) \{\s*if \(pending\.exchange\(true\)\) \{\s*return;/.test(wardrobe), 'the wardrobe poll repeats on the timer, one at a time');
assert(wardrobe.includes('DovahHub::GameThread::After(a_delay, [a_handle, a_id, a_tries, a_generation, a_reason]()'), 'a re-dress waits on the timer');
assert(wardrobe.includes('DovahHub::GameThread::After(std::chrono::seconds(seconds), [handle, id, generation, loadGeneration]()'), 'a hair retint waits on the timer');
assert(/Timer::Shared\(\)\.Every\(std::chrono::milliseconds\(150\), \[\]\(\) \{\s*if \(!following\.load\(\) \|\| pending\.exchange\(true\)\) return;/.test(read('src/Talk.cpp')), 'the talk poll repeats on the timer');
assert(read('src/hub/PageCalls.inc').includes('DovahHub::GameThread::After(std::chrono::milliseconds(2500), []()'), 'the companions refresh waits on the timer');
assert(read('src/hub/Smithing.inc').includes('DovahHub::GameThread::After(std::chrono::milliseconds(700), []() { SendImproveSnapshot("after rebuild"); });'), 'the improve snapshot waits on the timer');
assert(read('src/hub/Wheels.inc').includes('DovahHub::GameThread::After(std::chrono::milliseconds(400), []()'), 'opening the wheel waits on the timer');
assert(/Timer::Shared\(\)\.Every\(std::chrono::milliseconds\(100\), \[own\]\(\) \{\s*if \(!g_ticking\.load\(\)\) \{\s*DovahHub::Timer::Shared\(\)\.Cancel\(own->load\(\)\);/.test(read('src/SelfTestHost.cpp')), 'the self-test ticker stops itself (DHUB-262: its own id)');
assert(/Timer::Shared\(\)\.After\(std::chrono::milliseconds\(1500\), \[handle, id\]\(\)/.test(read('src/ModuleHost.cpp')), 'the test push runs from the timer thread, still a worker');

// Disk and image work on shared workers, each with an answer when they're full.
const queue = read('src/WorkQueue.h');
assert(/inline void PostDiskWork\(std::function<void\(\)> a_job, std::function<void\(\)> a_full\)\s*\{\s*if \(!WorkQueue::Shared<2, 64, DiskWrites>\(\)\.Post\(std::move\(a_job\)\) && a_full\) a_full\(\);/.test(queue), 'two shared disk workers, 64 waiting');
const surface = read('src/hub/PersonSurface.inc');
assert((surface.match(/DovahHub::PostDiskWork\(/g) || []).length === 2, 'portraits and cards are written on the disk workers');
assert(/\}, \[request\]\(\) \{\s*DovahHub::GameThread::Defer\(\[request\]\(\) \{[\s\S]{0,400}ReplyPortrait\(request, \{\}, "failed"\);/.test(surface), 'a portrait that can\'t be queued fails as a failed write');
assert(/\}, \[generation\]\(\) \{[\s\S]{0,300}SendCardSaved\(false, std::string\("The card could not be saved\."\)\);/.test(surface), 'a card that can\'t be queued fails as a failed write');
assert(/DovahHub::PostDiskWork\(\[frame = std::move\(frame\), taken\]\(\)/.test(read('src/Scrapbook.cpp')), 'scrapbook shots are written on the disk workers');
const map = read('src/hub/Map.inc');
assert(/WorkQueue::Shared<1, 4, MapBuilds>\(\)\.Post\(\[request = std::move\(request\)\]\(\) \{\s*struct Priority/.test(map), 'one map build at a time, below normal priority');
assert(/~Priority\(\) \{ SetThreadPriority\(GetCurrentThread\(\), THREAD_PRIORITY_NORMAL\); \}/.test(map), 'the worker gets its priority back');

// DHUB-269: web access's refresh that waits out its 5 s goes on the game thread's timer (main gives it
// GameThread::After), never a thread of its own.
{
  const web = read('src/WebAccess.cpp');
  const refresh = web.slice(web.indexOf('void RefreshDue()'), web.indexOf('bool IsLocal('));
  assert(refresh.includes('hooks.after(wait, [] { RefreshDue(); });') && !/std::thread|sleep_for/.test(refresh), 'the late refresh waits on the timer');
  assert(read('src/main.cpp').includes('[](auto a_delay, auto a_work) { DovahHub::GameThread::After(a_delay, std::move(a_work)); } });'), 'main gives web access the game thread\'s timer');
}

console.log('PASS timers and threads: waits on one timer thread, disk work on shared workers, every thread left has its reason');
