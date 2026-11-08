// DHUB-69: in some load orders SKSE's AddTask runs tasks on threads other than the game's main thread
// (The player's: story messages reached Keepsakes on four such threads). The game thread is RE::Main's; everything
// DovahHub_API.h promises on the game thread (onRequest, onEvent, every SKSE message, the module work it
// queues) goes there with a UI task, which runs on the main thread; and a milestone tier's title is found in
// its life-fact key.
// THREADS: no game work uses AddTask any more; the one left only logs which thread it ran on. And since the
// game runs UI tasks queued from a UI task in the same pass, a task that waits for the game tries again on a
// timer (GameThread::After), never by queueing itself straight away.
const fs = require('node:fs'), path = require('node:path'), assert = require('node:assert/strict');
const gt = fs.readFileSync('src/GameThread.h', 'utf8'), host = fs.readFileSync('src/ModuleHost.cpp', 'utf8');
const main = fs.readFileSync('src/main.cpp', 'utf8'), bio = fs.readFileSync('src/Biography.cpp', 'utf8'), api = fs.readFileSync('src/api/DovahHub_API.h', 'utf8');
const read = f => fs.readFileSync(f, 'utf8');
function sources(dir) {
  return fs.readdirSync(dir, { withFileTypes: true }).flatMap(e => {
    const p = path.join(dir, e.name);
    if (e.isDirectory()) return e.name === 'third_party' ? [] : sources(p);
    return /\.(cpp|h)$/.test(e.name) ? [p] : [];
  });
}
const all = sources('src').map(f => ({ f: f.replace(/\\/g, '/'), s: read(f) }));
// The game thread is RE::Main's, the thread SKSE loaded the plugin on until it has one.
assert(gt.includes('const auto* main = RE::Main::GetSingleton();') && gt.includes('return main ? main->threadID : 0;'));
assert(host.includes('return GameThread::Here(g_gameThread.load());'), 'OnGameThread asks RE::Main');
assert(!/AddTask\(\[\]\(\) \{\s*DovahHub::ModuleHost::MarkGameThread\(\);/.test(main), 'no task marks the game thread any more');
assert(main.includes('logger::info("DovahHub: game thread is {} (RE::Main); this AddTask task ran on {}"'), 'the log line at load');
// Moving work there: a UI task, checked again when it runs; never lost, and never tried again in the same pass.
assert(gt.includes('SKSE::GetTaskInterface()->AddUITask([work = std::move(a_work), a_fallback, a_tries]() mutable {'));
assert(/if \(Here\(a_fallback\) \|\| a_tries <= 0\)/.test(gt), 'bounded: after a few tries it runs anyway, with a warning');
assert(/std::thread\(\[work = std::move\(work\), a_fallback, a_tries\]\(\) mutable \{\s*std::this_thread::sleep_for\(kFrame\);\s*Post\(std::move\(work\), a_fallback, a_tries - 1\);/.test(gt), 'a retry waits a frame on its own thread');
assert(/inline void Defer\(std::function<void\(\)> a_work, std::uint32_t a_fallback = 0\)\s*\{\s*Post\(std::move\(a_work\), a_fallback\);/.test(gt), 'Defer is a UI task');
assert(/inline void After\(std::chrono::milliseconds a_delay[\s\S]{0,200}\(std::max\)\(a_delay, kFrame\)[\s\S]{0,200}std::this_thread::sleep_for\(delay\);\s*Post\(std::move\(work\), a_fallback\);/.test(gt), 'After waits at least a frame off the game thread, then posts');
// No game work uses AddTask: the one call left is the load-time log line.
const addTasks = all.flatMap(({ f, s }) => [...s.matchAll(/->AddTask\(/g)].map(m => ({ f, at: m.index, s })));
assert.equal(addTasks.length, 1, 'one AddTask left in DovahHub: ' + addTasks.map(a => a.f).join(', '));
{
  const { f, at, s } = addTasks[0];
  assert.equal(f, 'src/main.cpp');
  const body = s.slice(at, s.indexOf('});', at));
  assert(/^->AddTask\(\[\]\(\) \{\s*logger::info\("DovahHub: game thread is \{\} \(RE::Main\); this AddTask task ran on \{\}", DovahHub::GameThread::Id\(\), ::GetCurrentThreadId\(\)\);\s*$/.test(body), 'the AddTask left only logs');
}
assert(!all.some(({ s }) => /tasks->AddTask|task->AddTask/.test(s)), 'no AddTask through a saved interface either');
// Everything module-facing goes through it.
assert(!/GetTaskInterface\(\)->AddTask\(|tasks->AddTask\(/.test(host), 'ModuleHost queues nothing with AddTask');
assert(/void Dispatch\(std::uint32_t a_type, const std::string& a_json\)\s*\{\s*GameThread::Run\(/.test(host), 'messages are sent on the game thread');
assert(/void Fire\(const Module& a_module, const char\* a_event\)[\s\S]{0,200}GameThread::Run\(\[onEvent = a_module\.onEvent/.test(host), 'onEvent on the game thread');
assert(/Later\(\[token, module, request, sent\]\(\) \{/.test(host) && /Later\(\[tab, token, refId, name, race\]\(\) \{/.test(host), 'onRequest ("call", "section") on the game thread');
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
  for (const m of s.matchAll(/(?:AddUITask|GameThread::Defer|GameThread::Run|\bDefer)\(/g)) {
    const fn = defs.filter(x => x.j < m.index && m.index < x.k).sort((a, b) => b.j - a.j)[0];
    if (!fn) continue;
    const j = s.indexOf('{', m.index);
    let body = s.slice(j, close(s, j, '{', '}'));
    // Calls made from a timer are fine: strip After(...) and std::thread(...) before looking.
    for (let a; (a = body.search(/GameThread::After\(|std::thread\(/)) >= 0;) body = body.slice(0, a) + body.slice(close(body, body.indexOf('(', a), '(', ')') + 1);
    // Not a member of something else (messaging->Dispatch is SKSE's).
    if (new RegExp('(?<![.>\\w])' + fn.name + '\\(').test(body)) selfQueued.push(f + ' ' + fn.name);
  }
}
assert.deepEqual(selfQueued, [], 'tasks that queue themselves again in the same pass');
// The ones that wait for the game, each on a timer and with an end.
assert(/void RunWhenContainerSettled\(std::function<void\(\)> a_task\)\s*\{\s*DovahHub::GameThread::Defer\([\s\S]{0,400}DovahHub::GameThread::After\(std::chrono::duration_cast<std::chrono::milliseconds>\(g_containerSettleAt - now\),/.test(main), 'container moves wait for the menu on a timer');
assert(/void RunChargeRequest\(ChargeRequest a_request, int a_tries\)\s*\{\s*DovahHub::GameThread::After\(std::chrono::milliseconds\(50\),[\s\S]{0,700}if \(a_tries > 0\) \{\s*RunChargeRequest\(a_request, a_tries - 1\);/.test(main), 'charging waits for the inventory menu, a few times');
assert(/void NotifyWhenDressed\(RE::ActorHandle a_handle, int a_tries = 34\)\s*\{\s*DovahHub::GameThread::After\(std::chrono::milliseconds\(150\),[\s\S]{0,300}a_tries > 0\) \{\s*NotifyWhenDressed\(a_handle, a_tries - 1\);/.test(main), 'dressing is checked every 150 ms, a few times');
assert(/retries\.fetch_add\(1\) < 4\) \{\s*DovahHub::GameThread::After\(std::chrono::milliseconds\(400\), \[\]\(\) \{ SendPlayerOutfitState\(\); \}\);/.test(main), 'player outfit state tries again on a timer, four times');
const outfits = read('src/PlayerOutfits.cpp');
assert(outfits.includes('DovahHub::GameThread::After(DovahHub::GameThread::kFrame,[op](){Step(op);});') && outfits.includes('if(++op->steps>static_cast<int>(kMaxPieces*2+1) || signature==op->previous)'), 'outfit pieces change a frame apart, with a step limit');
const scrapbook = read('src/Scrapbook.cpp');
assert(/void Later\(std::uint64_t eventId, std::uint64_t boundary, int tries, int delayMs\)\s*\{\s*DovahHub::GameThread::After\(std::chrono::milliseconds\(delayMs\), \[eventId, boundary, tries\]\(\) \{ Attempt\(eventId, boundary, tries\); \}\);/.test(scrapbook), 'a scrapbook shot tries again on a timer');
// The rule modules follow, in the header.
assert(api.includes('"The game thread" is the game\'s main thread, RE::Main::GetSingleton()->threadID.') && api.includes('AddUITask (UI tasks run on the game thread)'));
// Diagnostics where game work could still find itself off the game thread.
assert(bio.includes('GameThread::Note("a Your Story event task");') && main.includes('GameThread::Note("Journey\'s load check");'));
// The milestone tier's title from its life-fact key.
assert(bio.includes('std::string_view(e.key).starts_with("life:") ? std::string_view(e.key).substr(5)') && bio.includes('if (!module && e.kind=="milestone" && milestone.starts_with("milestone:")) {'));
console.log('PASS game thread: RE::Main is the game thread; no game work uses AddTask (one log-only task left); nothing queues itself again in the same pass, waits go on a timer; messages, onRequest and onEvent reach the game thread by UI task; milestone titles from life-fact keys');
