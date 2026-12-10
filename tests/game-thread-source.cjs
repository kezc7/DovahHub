// DHUB-69: in some load orders SKSE's AddTask runs tasks on threads other than the game's main thread
// (in the playtest log, story messages reached Keepsakes on four such threads). The game thread is RE::Main's; everything
// DovahHub_API.h promises on the game thread (onRequest, onEvent, every SKSE message, the module work it
// queues) goes there with a UI task, which runs on the main thread; and a milestone tier's title is found in
// its life-fact key.
// THREADS: no game work uses AddTask any more; the one left only logs which thread it ran on. And since the
// game runs UI tasks queued from a UI task in the same pass, a task that waits for the game tries again on a
// timer (GameThread::After), never by queueing itself straight away.
const fs = require('node:fs'), path = require('node:path'), assert = require('node:assert/strict');
const gt = fs.readFileSync('src/GameThread.h', 'utf8'), host = fs.readFileSync('src/ModuleHost.cpp', 'utf8');
const main = require('./lib/source.cjs').readSource('src/main.cpp'), bio = fs.readFileSync('src/Biography.cpp', 'utf8'), api = fs.readFileSync('src/api/DovahHub_API.h', 'utf8');
const read = f => require('./lib/source.cjs').readSource(f);
function sources(dir) {
  return fs.readdirSync(dir, { withFileTypes: true }).flatMap(e => {
    const p = path.join(dir, e.name);
    if (e.isDirectory()) return e.name === 'third_party' ? [] : sources(p);
    return /\.(cpp|h)$/.test(e.name) ? [p] : [];
  });
}
const all = sources('src').map(f => ({ f: f.replace(/\\/g, '/'), s: read(f) }));
// PUMP: neither SKSE queue reaches the game thread in every load order (session 5: UI tasks on worker threads
// all session). The game thread is the thread the frame update runs on; DovahHub hooks the main loop's call
// to it and runs queued work there (api/DovahGameThread.h, shared with the suite).
const pump = read('src/api/DovahGameThread.h'), magelight = read('src/host/MagelightView.cpp');
assert(gt.includes('#include "api/DovahGameThread.h"'));
assert(/inline std::uint32_t Id\(\)\s*\{\s*const auto pump = DovahGameThread::Id\(\);\s*return pump \? pump : MainId\(\);/.test(gt), 'the frame\'s thread once seen, RE::Main\'s before');
assert(host.includes('return GameThread::Here(g_gameThread.load());'), 'OnGameThread asks the game thread');
assert(!/AddTask\(\[\]\(\) \{\s*DovahHub::ModuleHost::MarkGameThread\(\);/.test(main), 'no task marks the game thread');
assert(main.includes('logger::info("DovahHub: game thread is {} (RE::Main {}, pump {}); this AddTask task ran on {}"'), 'the log line at load');
// Installed first thing, before anything queues game work.
assert(/SKSE::Init\(a_skse\);\s*DovahHub::ModuleHost::MarkGameThread\(\);\s*logger::info\("DovahHub: plugin load"\);\s*\/\/[^\n]*\n\s*DovahGameThread::Install\("DovahHub", true\);/.test(main), 'the pump is installed at plugin load');
// DovahHub's own helpers all post to it.
assert(/inline void Defer\([^\n]*\)\s*\{\s*DovahGameThread::Post\(Place\(a_where\), std::move\(a_work\)\);/.test(gt), 'Defer posts to the pump');
// DHUB-191: in place, through Boundary::Run, so a throw is logged as the pump logs queued work.
assert(/inline void Run\([^\n]*\)\s*\{\s*if \(Here\(a_fallback\)\) \{\s*(?:\/\/[^\n]*\n\s*)*Boundary::Run\(Place\(a_where\), a_work\);\s*return;\s*\}\s*Defer\(/.test(gt), 'Run runs in place on the game thread, caught');
// DHUB-193: the wait is on the one timer thread.
assert(/inline Timer::Id After\([\s\S]{0,400}\(std::max\)\(a_delay, kFrame\)[\s\S]{0,200}Timer::Shared\(\)\.After\(delay, \[work = std::move\(a_work\), a_fallback, a_where\]\(\) \{ Defer\(work, a_fallback, a_where\); \}/.test(gt), 'After waits at least a frame off the game thread, then posts');
// The pump: one snapshot a frame, before the frame update, which it then calls.
assert(/const auto batch = Take\(\);/.test(pump) && /for \(const auto& job : batch\)/.test(pump), 'a frame runs a snapshot');
assert(/const auto drained = s\.queue\.Drain\(\);[\s\S]{0,400}reinterpret_cast<void \(\*\)\(void\*\)>\(s\.original\)\(a_main\);/.test(pump), 'work runs, then the frame update');
assert(pump.includes('game-thread pump: first frame on thread {}; RE::Main\'s threadID is {}, plugins loaded on thread {}{}'), 'the first frame\'s thread is logged');
assert(/drained\.ms > kSlowMs && !s\.slowTold\.exchange\(true\)/.test(pump), 'a slow frame is logged once');
// The hook never stops the game: no CommonLib trampoline or ID lookup that fails hard, every check before writing.
assert(!/write_call|write_branch|GetTrampoline|AllocTrampoline|REL::ID\(|RELOCATION_ID\(/.test(pump), 'patched by hand, IDs looked up safely');
assert(/if \(!found\[0\]\)[\s\S]{0,8000}std::memcpy\(reinterpret_cast<void\*>\(site \+ 1\), &rel, sizeof\(rel\)\);/.test(pump), 'checks come before the write');
assert(/if \(detail::InstallHook\(why\)\)[\s\S]{0,300}s\.mode = detail::kFallback;\s*SKSE::log::warn\("\{\}: game-thread pump not installed: \{\}", s\.name, why\);\s*detail::HoldAll\(s\.queue\.Take\(\), "the hook isn't installed"\);/.test(pump), 'a hook that can\'t be installed falls back, with the reason');
assert(/inline void Watch\(\)[\s\S]{0,800}ToFallback\("no frame has reached the hook for a minute"\)/.test(pump), 'frames stopping falls back');
// Other mods: DovahHub's pump when it serves one, otherwise their own chained hook.
assert(/const auto\* hub = detail::FindHub\(\);\s*if \(DOVAHHUB_API::HasPump\(hub\)\)/.test(pump), 'a mod uses DovahHub\'s pump when there is one');
assert(/case kHub:\s*if \(s\.hub->RunOnGameThread\(a_job\.fn, a_job\.ctx\) == DOVAHHUB_API::Result::Ok\) return true;\s*return Hold\(a_job, "DovahHub's pump refused the work"\);/.test(pump), 'work DovahHub refuses is held');
// DHUB-123: the fallback never runs game work off the game thread. Held work runs only in a pass that checks the
// thread (Held::Pass) or a frame; retrying is never permission to run, and nothing else calls a job's fn.
assert(!/a_tries/.test(pump), 'no retry count that ends in running anyway');
assert(/Drained Pass\(std::uint32_t a_me, std::uint32_t a_frame, std::uint32_t a_main\)\s*\{\s*if \(!Verified\(a_me, a_frame, a_main\)\) return \{\};\s*return queue_\.Drain\(\);/.test(pump), 'a pass runs nothing off the game thread');
assert(/return a_me != 0 && \(a_frame != 0 \? a_me == a_frame : a_me == a_main\);/.test(pump), 'the frames\' thread once seen, RE::Main\'s before, never an unknown one');
assert.deepEqual([...pump.matchAll(/\b(?:a_job|job)\.fn\(/g)].length, 1, 'one place runs a job: the queue\'s drain');
assert(/for \(const auto& job : batch\) \{\s*const auto at = Clock::now\(\);\s*job\.fn\(job\.ctx\);/.test(pump));
assert(/if \(Verified\(me, frame, main\)\) \{\s*s\.misses = 0;\s*s\.held\.Pass\(me, frame, main\);\s*return;\s*\}/.test(pump), 'a UI task runs held work only on the game thread');
assert(/if \(s\.held\.Size\(\)\) s\.held\.Pass\(me, s\.gameThread\.load\(\), 0\);\s*const auto drained = s\.queue\.Drain\(\);/.test(pump), 'a frame runs held work first, on its own thread');
assert(/known = HasIds\(\{ id \}\)\[0\];[\s\S]{0,400}if \(!known\) return 0;\s*const auto\* main = RE::Main::GetSingleton\(\);/.test(pump), 'RE::Main is asked only when its ID is there');
assert(/inline constexpr std::size_t kHeldMax = 4096;/.test(pump) && /if \(queue_\.PushBounded\(a_job, max_\)\) return true;\s*refused_\.fetch_add\(1\);\s*if \(a_job\.drop\) a_job\.drop\(a_job\.ctx\);\s*return false;/.test(pump), 'bounded; refused work is freed, never run');
assert(/detail::Send\(\{ &detail::RunBox, box, a_where, &detail::DropBox \}\);/.test(pump), 'Post\'s boxes are freed when refused');
assert(/if \(s\.fallbackTold\.exchange\(true\)\) return;\s*SKSE::log::warn\("\{\}: game-thread pump: fallback in use \(\{\}\)/.test(pump), 'the fallback and why, said once');
assert(/std::call_once\(once, \[\]\(\) \{\s*std::thread\(\[\]\(\) \{/.test(pump), 'one watch thread');
// The API.
assert(api.includes('inline constexpr std::uint32_t kHostWithPump = 9704;'));
assert(/Result \(\*RemoveLibraryEntry\)\(ModuleId module, const char\* key\);[\s\S]{0,2200}Result \(\*RunOnGameThread\)\(void \(\*fn\)\(void\* ctx\), void\* ctx\);[\s\S]{0,200}bool \(\*IsGameThread\)\(\);[\s\S]{0,200}std::uint32_t \(\*GameThreadId\)\(\);/.test(api), 'appended after RemoveLibraryEntry (later versions append after it)');
assert(api.includes('return api && api->hostVersionNumber >= kHostWithPump && api->RunOnGameThread'), 'version first, then the fields');
assert(host.includes('g_api.RunOnGameThread = &Guarded<&ApiRunOnGameThread>::Call;') && host.includes('g_api.IsGameThread = &Guarded<&ApiIsGameThread>::Call;') && host.includes('g_api.GameThreadId = &Guarded<&ApiGameThreadId>::Call;'));
assert(/Result ApiRunOnGameThread\(void \(\*a_fn\)\(void\*\), void\* a_ctx\)\s*\{\s*if \(!a_fn\) return Result::InvalidArgument;[\s\S]{0,300}return DovahGameThread::detail::Send\(\{ a_fn, a_ctx, nullptr \}\) \? Result::Ok : Result::Busy;/.test(host), 'refused work is Busy, and ctx stays the caller\'s');
// Magelight's page calls come in by the pump (a queue: safe inside a frame); its PostGameTask only without one.
assert(/if \(DovahGameThread::Pumping\(\)\) \{\s*if \(!DovahGameThread::detail::Send\(\{ &RunOnGameThread, call, "a Magelight page call" \}\)\) delete call;\s*return;\s*\}\s*if \(g_api->PostGameTask/.test(magelight));
// Nothing posts game work through SKSE's queues: the one AddUITask is the header's fallback, the one AddTask the
// load-time log line.
const queues = all.flatMap(({ f, s }) => [...s.matchAll(/->AddTask\(|->AddUITask\(|\bAddUITask\(\[/g)].map(m => ({ f, at: m.index, s, what: m[0] })));
const uiTasks = queues.filter(q => q.what.includes('UITask'));
assert.deepEqual(uiTasks.map(q => q.f), ['src/api/DovahGameThread.h'], 'UI tasks only in the fallback');
assert(/inline void Look\(\)[\s\S]{0,600}tasks->AddUITask\(\[\]\(\) \{ LookHere\(\); \}\);/.test(pump), 'the UI task only looks for the game thread');
const addTasks = queues.filter(q => q.what.includes('->AddTask('));
assert.equal(addTasks.length, 1, 'one AddTask left in DovahHub: ' + addTasks.map(a => a.f).join(', '));
{
  const { f, at, s } = addTasks[0];
  assert.equal(f, 'src/main.cpp');
  const body = s.slice(at, at + s.slice(at).search(/\}\);\r?\n/));
  assert(/^->AddTask\(\[\]\(\) \{\s*logger::info\("DovahHub: game thread is \{\} \(RE::Main \{\}, pump \{\}\); this AddTask task ran on \{\}", DovahHub::GameThread::Id\(\),\s*DovahHub::GameThread::MainId\(\), DovahGameThread::Id\(\), ::GetCurrentThreadId\(\)\);\s*$/.test(body), 'the AddTask left only logs');
}
assert(!all.some(({ s }) => /tasks->AddTask|task->AddTask/.test(s)), 'no AddTask through a saved interface either');
// Everything module-facing goes through it.
assert(!/GetTaskInterface\(\)->AddTask\(|tasks->AddTask\(/.test(host), 'ModuleHost queues nothing with AddTask');
assert(/void Dispatch\(std::uint32_t a_type, const std::string& a_json\)\s*\{\s*GameThread::Run\(/.test(host), 'messages are sent on the game thread');
// DHUB-159: on the game thread, and only while the module is still registered (Registry::Call).
assert(/void Fire\(const Module& a_module, const char\* a_event\)[\s\S]{0,400}GameThread::Run\(\[handle = a_module\.handle, onEvent = a_module\.onEvent[\s\S]{0,200}Registry::Call call\{ Modules::Modules\(\), handle \};\s*if \(call\) onEvent\(/.test(host), 'onEvent on the game thread, only while registered');
assert(/Later\(DovahHub::SaveLifecycle::Lifecycle\(\)\.ForSaveOr\(\[token, module, request, sent\]\(\) \{/.test(host) && /Later\(\[tab, token, refId, name, race, raceKey, role\]\(\) \{/.test(host), 'onRequest ("call", "section") on the game thread');
assert(bio.includes('if (!message.empty()) ModuleHost::Dispatch(DOVAHHUB_API::kMsgStoryEvent,message);'), 'story messages through Dispatch');
// No task queues its own function again straight away (same pass); waiting goes through After.
function close(s, j, open, shut) { let d = 0, k = j; for (; k < s.length; ++k) { if (s[k] === open) d++; else if (s[k] === shut) { d--; if (d === 0) break; } } return k; }
const selfQueued = [];
for (const { f, s } of all) {
  if (f.endsWith('GameThread.h')) continue;
  const lines = s.split('\n');
  const defs = [];
  let off = 0;
  for (let i = 0; i < lines.length; ++i) {
    const t = lines[i];
    const d = /^\s{0,12}(?:static |inline )?[\w:<>,\s\*&]+?\b([A-Za-z_]\w*)\(([^;]*)\)\s*(?:const)?\s*$/.exec(t);
    if (d && !/^\s*(if|for|while|switch|return|else|catch)\b/.test(t) && lines[i + 1] && /^\s*\{/.test(lines[i + 1])) {
      const j = off + t.length + 1 + lines[i + 1].indexOf('{');
      defs.push({ name: d[1], j, k: close(s, j, '{', '}') });
    }
    off += t.length + 1;
  }
  for (const m of s.matchAll(/(?:GameThread::Defer|GameThread::Run|\bDefer)\(/g)) {
    const fn = defs.filter(x => x.j < m.index && m.index < x.k).sort((a, b) => b.j - a.j)[0];
    if (!fn) continue;
    const j = s.indexOf('{', m.index);
    let body = s.slice(j, close(s, j, '{', '}'));
    // Calls made from a timer are fine: strip After(...) and std::thread(...) before looking.
    for (let a; (a = body.search(/GameThread::After\(|std::thread\(/)) >= 0;) body = body.slice(0, a) + body.slice(close(body, body.indexOf('(', a), '(', ')') + 1);
    // Not a member of something else (messaging->Dispatch is SKSE's), nor another namespace's function of the same name
    // (DHUB-214: the list's API Open queues Hub::Open).
    if (new RegExp('(?<![.>\\w:])' + fn.name + '\\(').test(body)) selfQueued.push(f + ' ' + fn.name);
  }
}
// DHUB-215: Heraldry's waits, as DovahHeraldry shipped them (DHR-94): its Defer is DovahGameThread::Post, which runs at the
// next frame and never in the pass that posted it, so each of these looks once a frame until its thing is there. Named
// one by one: a new one still fails here.
const heraldryWaits = ['src/features/heraldry/HomeBanners.cpp DressWhenLoaded', 'src/features/heraldry/SelfTest.cpp Tick',
  'src/features/heraldry/SelfTest.cpp WaitToStart', 'src/features/heraldry/StandingBanners.cpp DressWhenLoaded',
  'src/features/heraldry/StandingBanners.cpp WaitForPlacement', 'src/features/heraldry/StandingBanners.cpp FindDropped'];
assert(/inline void Defer\(const char\* a_where, std::function<void\(\)> a_work\) \{ DovahGameThread::Post\(a_where, std::move\(a_work\)\); \}/.test(read('src/features/heraldry/GameThread.h')),
  "Heraldry's Defer is the pump's Post (next frame)");
assert(read('src/api/DovahGameThread.h').includes('work posted while it runs waits for the next frame'), 'and Post never runs in the same pass');
assert.deepEqual(selfQueued.filter(q => !heraldryWaits.includes(q)), [], 'tasks that queue themselves again in the same pass');
// DHUB-215 (merge design section 8): one pump in DovahHub. No feature carries its own copy of the pump's header.
const pumpCopies = fs.readdirSync('src/features', { recursive: true }).map(f => f.replace(/\\/g, '/')).filter(f => /(^|\/)DovahGameThread\.h$/.test(f));
assert.deepEqual(pumpCopies, [], 'no DovahGameThread.h copy under src/features');
// The ones that wait for the game, each on a timer and with an end.
assert(/void RunWhenContainerSettled\(std::function<void\(\)> a_task\)\s*\{\s*DovahHub::GameThread::Defer\([\s\S]{0,400}DovahHub::GameThread::After\(std::chrono::duration_cast<std::chrono::milliseconds>\(g_containerSettleAt - now\),/.test(main), 'container moves wait for the menu on a timer');
assert(/void RunChargeRequest\(ChargeRequest a_request, int a_tries\)\s*\{\s*DovahHub::GameThread::After\(std::chrono::milliseconds\(50\),[\s\S]{0,700}if \(a_tries > 0\) \{\s*RunChargeRequest\(a_request, a_tries - 1\);/.test(main), 'charging waits for the inventory menu, a few times');
// DHUB-190: and it stops once DovahHub closes or another save is loaded.
assert(/void NotifyWhenDressed\(RE::ActorHandle a_handle, int a_tries = 34, std::uint64_t a_generation = g_characterGeneration\.load\(\)\)\s*\{\s*DovahHub::GameThread::After\(std::chrono::milliseconds\(150\), \[a_handle, a_tries, a_generation\]\(\) \{\s*if \(!g_isOpen \|\| a_generation != g_characterGeneration\.load\(\)\) \{\s*return;\s*\}[\s\S]{0,300}a_tries > 0\) \{\s*NotifyWhenDressed\(a_handle, a_tries - 1, a_generation\);/.test(main), 'dressing is checked every 150 ms, a few times');
assert(/retries\.fetch_add\(1\) < 4\) \{\s*DovahHub::GameThread::After\(std::chrono::milliseconds\(400\), \[\]\(\) \{ SendPlayerOutfitState\(\); \}\);/.test(main), 'player outfit state tries again on a timer, four times');
const outfits = read('src/PlayerOutfits.cpp');
assert(outfits.includes('DovahHub::GameThread::After(DovahHub::GameThread::kFrame,[op](){Step(op);});') && outfits.includes('if(++op->steps>static_cast<int>(kMaxPieces*2+1) || signature==op->previous)'), 'outfit pieces change a frame apart, with a step limit');
const scrapbook = read('src/Scrapbook.cpp');
assert(/void Later\(std::uint64_t eventId, std::uint64_t boundary, int tries, int delayMs\)\s*\{\s*DovahHub::GameThread::After\(std::chrono::milliseconds\(delayMs\), \[eventId, boundary, tries\]\(\) \{ Attempt\(eventId, boundary, tries\); \}\);/.test(scrapbook), 'a scrapbook shot tries again on a timer');
// The rule modules follow, in the header.
assert(api.includes('"The game thread" is the thread the game\'s frame update runs on, as DovahHub\'s pump sees it') && api.includes('RunOnGameThread (after HasPump), or with DovahGameThread.h') && !api.includes('AddUITask (UI tasks run on the game thread)'));
// Diagnostics where game work could still find itself off the game thread.
assert(bio.includes('GameThread::Note("a Your Story event task");') && main.includes('GameThread::Note("Journey\'s load check");'));
// The milestone tier's title from its life-fact key.
assert(bio.includes('std::string_view(e.key).starts_with("life:") ? std::string_view(e.key).substr(5)') && bio.includes('if (!module && e.kind=="milestone" && milestone.starts_with("milestone:")) {'));
console.log('PASS game thread: the pump runs DovahHub\'s game work at the start of each frame, on the frame\'s thread; its hook is checked before it is written and falls back, never stops the game; the API serves it to other mods; no game work uses SKSE\'s queues (one log-only AddTask, the fallback\'s UI task); nothing queues itself again in the same pass, waits go on a timer; messages, onRequest and onEvent reach the game thread; milestone titles from life-fact keys');
