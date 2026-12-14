// DHUB-184 and DHUB-190: file reads the page asks for go through shared work queues (never a thread per call), and
// the smaller save-boundary and threading fixes stay in place.
const assert = require('node:assert');
const fs = require('node:fs');
const read = file => fs.readFileSync(file, 'utf8');

const pictures = read('src/Pictures.cpp');  // DHUB-195: moved out of hub/Pictures.inc
assert(pictures.includes('DovahHub::WorkQueue::Shared<2, 64, PictureReads>().Post('), 'pictures are read on two shared workers');
assert(!/std::thread\(\[path, folder, name/.test(pictures), 'no thread per picture');
assert(/if \(!queued\) \{[\s\S]{0,400}"dataUrl\\":null" \+ idField \+ "\}\);"/.test(pictures),  // DHUB-249: with the request id
       'a picture past the limit is answered at once, so the page never waits on it');

const host = read('src/ModuleHost.cpp');
assert(host.includes('DovahHub::WorkQueue::Shared<1, 16, ModuleFileReads>().Post([id]()'), 'module pages are read on one shared worker');
assert(/if \(!queued\) \{[\s\S]{0,300}\{ "error", "busy" \}/.test(host), 'a module page past the limit is answered busy');
const modules = read('web/modules.js');
assert(/files\.error === 'busy' && \(entry\.filesRetries \|\| 0\) < 5/.test(modules), 'the page asks again after busy, a few times');

const queue = read('src/WorkQueue.h');
assert(queue.includes('static auto* queue = new WorkQueue(Workers, MaxWaiting);'), 'shared queues are never destroyed, so a late worker never touches a freed one');

const homes = read('src/Homes.cpp');
assert(homes.includes('std::vector<RE::FormID> ActorIds()') && /ActorIds\(\)\s*\{\s*const std::lock_guard lock\{ actorIdsMutex \};/.test(homes), 'actor ids are built and copied under their lock');
assert(/const std::lock_guard ids\{ actorIdsMutex \};[^\n]*\n\s*actorIds\.clear\(\);/.test(homes), 'Revert empties them under the same lock');

const family = read('src/Family.cpp');
assert(!family.includes('static std::chrono::steady_clock::time_point lastScan'), 'the rescan throttle is not a function static');
assert(family.includes('storageQuest=0; lastScan={};'), 'Revert resets the rescan throttle');

const view = read('src/host/HostView.cpp');
assert(view.includes('std::atomic<ConsoleCallback> g_consoleCallback{ nullptr };') && view.includes('g_consoleCallback.load()') && view.includes('g_consoleCallback.store(a_callback);'), 'the console callback is atomic');

console.log('PASS background reads: pictures and module pages on shared, bounded, never-freed queues, answered when full; actor ids locked; Family rescan reset on Revert; atomic console callback');
