// DHUB-69: in some load orders SKSE's AddTask runs tasks on threads other than the game's main thread
// (The player's: story messages reached Keepsakes on four such threads). The game thread is RE::Main's; everything
// DovahHub_API.h promises on the game thread (onRequest, onEvent, every SKSE message, the module work it
// queues) goes there with a UI task, which runs on the main thread; and a milestone tier's title is found in
// its life-fact key.
const fs = require('node:fs'), assert = require('node:assert/strict');
const gt = fs.readFileSync('src/GameThread.h', 'utf8'), host = fs.readFileSync('src/ModuleHost.cpp', 'utf8');
const main = fs.readFileSync('src/main.cpp', 'utf8'), bio = fs.readFileSync('src/Biography.cpp', 'utf8'), api = fs.readFileSync('src/api/DovahHub_API.h', 'utf8');
// The game thread is RE::Main's, the thread SKSE loaded the plugin on until it has one.
assert(gt.includes('const auto* main = RE::Main::GetSingleton();') && gt.includes('return main ? main->threadID : 0;'));
assert(host.includes('return GameThread::Here(g_gameThread.load());'), 'OnGameThread asks RE::Main');
assert(!/AddTask\(\[\]\(\) \{\s*DovahHub::ModuleHost::MarkGameThread\(\);/.test(main), 'no task marks the game thread any more');
assert(main.includes('logger::info("DovahHub: game thread is {} (RE::Main); this AddTask task ran on {}"'), 'the log line at load');
// Moving work there: a UI task, checked again when it runs; never lost.
assert(gt.includes('SKSE::GetTaskInterface()->AddUITask([work = std::move(a_work), a_fallback, a_tries]() mutable {') && gt.includes('Run(std::move(work), a_fallback, a_tries - 1);'));
assert(/if \(Here\(a_fallback\) \|\| a_tries <= 0\)/.test(gt), 'bounded: after a few tries it runs anyway, with a warning');
// Everything module-facing goes through it.
assert(!/GetTaskInterface\(\)->AddTask\(|tasks->AddTask\(/.test(host), 'ModuleHost queues nothing with AddTask');
assert(/void Dispatch\(std::uint32_t a_type, const std::string& a_json\)\s*\{\s*GameThread::Run\(/.test(host), 'messages are sent on the game thread');
assert(/void Fire\(const Module& a_module, const char\* a_event\)[\s\S]{0,200}GameThread::Run\(\[onEvent = a_module\.onEvent/.test(host), 'onEvent on the game thread');
assert(/Later\(\[token, module, request, sent\]\(\) \{/.test(host) && /Later\(\[tab, token, refId, name, race\]\(\) \{/.test(host), 'onRequest ("call", "section") on the game thread');
assert(bio.includes('if (!message.empty()) ModuleHost::Dispatch(DOVAHHUB_API::kMsgStoryEvent,message);'), 'story messages through Dispatch');
// The rule modules follow, in the header.
assert(api.includes('"The game thread" is the game\'s main thread, RE::Main::GetSingleton()->threadID.') && api.includes('AddUITask (UI tasks run on the game thread)'));
// Diagnostics where AddTask still runs DovahHub's own game work.
assert(bio.includes('GameThread::Note("a Your Story event task");') && main.includes('GameThread::Note("Journey\'s load check");'));
// The milestone tier's title from its life-fact key.
assert(bio.includes('std::string_view(e.key).starts_with("life:") ? std::string_view(e.key).substr(5)') && bio.includes('if (!module && e.kind=="milestone" && milestone.starts_with("milestone:")) {'));
console.log('PASS game thread: RE::Main is the game thread; messages, onRequest and onEvent reach it by UI task; the rule is in the header; milestone titles from life-fact keys');
