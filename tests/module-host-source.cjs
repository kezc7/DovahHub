const fs = require('node:fs');
const assert = require('node:assert/strict');
const main = fs.readFileSync('src/main.cpp', 'utf8');
const host = fs.readFileSync('src/ModuleHost.cpp', 'utf8') + fs.readFileSync('src/ModuleRegistry.cpp', 'utf8');
const talk = fs.readFileSync('src/Talk.cpp', 'utf8');
const page = fs.readFileSync('web/index.html', 'utf8');
const pack = fs.readFileSync('scripts/package.ps1', 'utf8');
// The export, version 1 only.
assert(host.includes('extern "C" __declspec(dllexport) const void* DovahHub_RequestApi(std::uint32_t a_version)'));
assert(host.includes('a_version == DOVAHHUB_API::kApiVersion1 ? DovahHub::ModuleHost::Table() : nullptr'));
// One relay listener and one for the page files; replies and pushes by their own names.
assert(main.includes('{ "dovahhubModuleCall", DovahHub::ModuleHost::OnModuleCall }') && main.includes('{ "dovahhubModuleFiles", DovahHub::ModuleHost::OnModuleFiles }'));
assert(host.includes('window.dovahhubModuleReply(') && host.includes('window.dovahhubModulePush(') && host.includes('window.dovahhubModuleFilesLoaded('));
assert(host.includes('{ "error", "no such module" }') && host.includes('{ "error", "unknown request" }'));
// The relay and pushes go through the task queue; game-thread calls refuse other threads.
assert(host.includes('SKSE::GetTaskInterface()->AddTask([token, module, request, sent]()'));
assert(host.includes('bool GameThreadOnly(const char* a_call)') && main.includes('DovahHub::ModuleHost::MarkGameThread();'));
// Open and close, the active tab, and when the page exists.
assert(main.includes('g_isOpen = true;\n            DovahHub::ModuleHost::SetOpen(true);') || main.includes('g_isOpen = true;\r\n            DovahHub::ModuleHost::SetOpen(true);'));
assert(main.includes('DovahHub::ModuleHost::SetOpen(false);') && main.includes('DovahHub::ModuleHost::OnActiveRoute(value);'));
assert(main.includes('DovahHub::ModuleHost::SetViewReady(true);'));
// Registered modules gate like markers; the page gets their details and the suite table.
assert(main.includes('DovahHub::ModuleHost::RegisteredIds()') && main.includes('"registeredModules') && main.includes('"suite'));
// Load order: page-only modules and the suite log at data load; DovahMenu at post-post-load and data load.
assert(main.includes('DovahHub::ModuleHost::LoadManifests();') && main.includes('DovahHub::ModuleHost::LogSuite();'));
assert(main.split('DovahHub::ModuleHost::ConnectDovahMenu();').length === 3);
assert(main.includes('DovahHub::ModuleHost::SetMenuHotkey(DovahHub::Core::OpenKeyName());'));
// Every wardrobe re-dress tells listeners.
assert(main.includes('DispatchOutfitChanged(person, outfit ? id : 0, situation, a_reason);') && main.includes('DOVAHHUB_API::kMsgOutfitChanged'));
// Chronicle when it answers, the subtitles otherwise; DovahWheel before Wheeler.
assert(talk.includes('chat->Subscribe(&desc, &chronicle)') && talk.includes('reading the subtitles itself'));
assert(main.includes('if (const auto* dovahWheel = DOVAHWHEEL_API::RequestApi())') && main.includes('const bool failed = statusCode ? result != 0 : result < 0;'));
// The page loads modules.js, and it ships.
assert(page.includes('<script src="modules.js"></script>') && pack.includes("modules.js"));
assert(page.includes('function routeTabClicked(tab, preservePendingModule)') && page.includes('function navGroupClicked(button)'));
console.log('PASS module host: export, relay, events, gating, load order, outfit messages, Chronicle and DovahWheel paths, packaging');
