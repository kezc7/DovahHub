// Fixes from the first Magelight run: the museum goes in pages, people are named as the game shows
// them, Magelight cuts the 3D hole itself, and module tabs without a DovahMenu entry get one.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const page = require('./lib/source.cjs').readPage();  // DHUB-195
const css = fs.readFileSync('web/hearth-shell.css', 'utf8');
const host = fs.readFileSync('src/ModuleHost.cpp', 'utf8');
const magelight = fs.readFileSync('src/host/MagelightView.cpp', 'utf8');
const web = fs.readFileSync('src/WebAccess.cpp', 'utf8');
const family = fs.readFileSync('src/Family.cpp', 'utf8');

// Museum: only the first page goes at once; the page asks for each next page (and again for a late
// one), shows the counts so far, and the list waits for every page.
const museum = main.slice(main.indexOf('    void SendMuseum('), main.indexOf('    void OnWebGetMuseum('));
assert(main.includes('constexpr std::size_t kMuseumPageBytes = 24 * 1024;') && main.includes('bytes + items[i].size() + 1 > kMuseumPageBytes - 160'));
// API review M2: a big script isn't only logged any more; it goes in parts (src/ScriptChunks.h).
assert(fs.readFileSync('src/host/MagelightView.cpp', 'utf8').includes('script.size() >= kBigScript') && fs.readFileSync('src/host/MagelightView.cpp', 'utf8').includes('DovahHub::ScriptChunks::Split('));
assert(page.includes("museumGaveUp = true;") && page.includes('s_f1f4f60ac4ac'));
assert(museum.includes('g_museumPages.push_back(std::move(script));'));
assert((museum.match(/ExecuteJavaScript\(/g) || []).length === 2, 'the unavailable answer and the first page only');
assert(museum.includes('g_viewApi->ExecuteJavaScript(view, g_museumPages.front().c_str());'));
assert(museum.includes('\\"send\\":{},\\"page\\":{},\\"pages\\":{}'));
assert(main.includes('{ "dovahhubMuseumPage", OnWebMuseumPage }') && main.includes('if (send != g_museumSend || page >= g_museumPages.size()'));
const handler = page.slice(page.indexOf('    window.dovahhubSetMuseum = function'), page.indexOf('    // The tab shows only when'));
assert(page.includes('if (incoming.received < incoming.pages) {') && page.includes('askMuseumPage(next);') && page.includes('incoming.missing.push(page + 1);'));
// Each page shows as it comes: the list is marked loaded before the next page is asked for.
const take = page.slice(page.indexOf('    function museumTakePages('), page.indexOf('    window.dovahhubSetMuseum = function'));
assert(take.indexOf('museumLoaded = true;') > 0 && take.indexOf('museumLoaded = true;') < take.indexOf('askMuseumPage(next);') && handler.includes('museumTakePages(incoming);'));
// Every script is ASCII, and each museum page sent is logged.
assert(main.includes('using DovahHub::JsEscape::EscapeJavaScriptString;') && main.includes('museum page {} of {} sent ({} bytes, send {})'));
assert(handler.includes('renderMuseumProgress();') && handler.includes('if (!incoming.got[payload.page])'));
assert(page.includes("window.wfTrace('museum page ' + (page + 1) + ' of ' + incoming.pages + ' late, asking again');"));
assert(page.includes("window.dovahhubMuseumPage(JSON.stringify({ send: incoming.send, page: page }));"));
assert(page.includes("window.wfTrace('museum: nothing came, asking again');"));

// Saved heads: redone once when the head rules changed for someone wearing headgear; the prefix stays.
assert(main.includes('constexpr std::string_view kAutoPortraitPrefix = "pr11_";'));
assert(main.includes('constexpr int kHeadRules = 2;'));
const autoFor = main.slice(main.indexOf('    std::string AutoPortraitFor(RE::Actor* a_actor)'), main.indexOf('    bool GameFileExists('));
assert(autoFor.includes('if (const int rules = HeadRulesOf(name); rules < kHeadRules) {') && autoFor.includes('drawn under head rules {}, now {}') && autoFor.includes('g_portraitKnown.erase(a_actor->GetFormID());'));
assert(main.includes('g_autoPortraits.insert(name);\n                StampHeadRules(name);') || main.includes('g_autoPortraits.insert(name);\r\n                StampHeadRules(name);'));

// Dismiss says why it found no follower system holding someone.
const dismiss = fs.readFileSync('src/Dismiss.cpp', 'utf8');
assert((dismiss.match(/: none, /g) || []).length === 4);

// Names: the reference's own name wherever a person is named.
assert(fs.readFileSync('src/pch.h', 'utf8').includes('inline const char* PersonName(RE::TESObjectREFR* a_ref)'));
for (const file of ['src/main.cpp', 'src/Together.cpp', 'src/Talk.cpp', 'src/Biography.cpp', 'src/Family.cpp']) {
  assert(!/\bactor->GetName\(\)/.test(require('./lib/source.cjs').readSource(file)), file);
}
// A Fertility child without an actor slot binds to the one loaded Fertility Mode actor of that shown name.
assert(family.includes('std::string_view(file->GetFilename())=="Fertility Mode.esm"') && family.includes('if (!added) it->second=0;'));
assert(family.indexOf('spawned.find(m.name)') < family.indexOf('if (m.actor && !uniqueActors.insert(m.actor).second)'));

// Magelight: the host cuts the hole and the shell drops its mask; PrismaUI keeps the mask.
assert(magelight.includes('g_api->QueryCapability("cutout") != 1') && magelight.includes('g_api->SetViewCutout(a_view, a_x, a_y, a_w, a_h)'));
assert(web.includes('bool SetCutout(') && /kInGameOnly = \{[\s\S]*"dovahhubSetCutout"[\s\S]*\};/.test(web));
assert(main.includes('{ "dovahhubSetCutout", OnWebSetCutout }'));
assert(css.includes('html.is-native-3d.is-host-cutout .hearth-shell { -webkit-mask-image: none; mask-image: none; }'));
const hole = page.slice(page.indexOf('    function updateNative3DHole()'), page.indexOf('    function sendPreviewRect('));
assert(!hole.includes("setProperty('--hole-"), 'every hole goes through setHole');
assert(!main.includes("until the PrismaUI port's phase 3"));

// DovahMenu: a "DovahHub > tab" entry only for a module without its own (it asks, or is page-only),
// synced as modules come and go.
assert(host.includes('if (module.tab.empty() || !module.menuRow || g_menu.entries.contains(module.handle))'));
assert(fs.readFileSync('src/ModuleRegistry.cpp', 'utf8').includes('module.menuRow = a_fromManifest || (Covers(a_desc, offsetof(Desc, menuRow), sizeof(Desc::menuRow)) && a_desc->menuRow);'));
assert(host.includes('const std::string name = "DovahHub \\xE2\\x80\\xBA " + module.tab;'));
assert((host.match(/SyncMenu\(\);/g) || []).length >= 4);
console.log('PASS museum in pages, shown names, Magelight cutout, DovahMenu module entries');

// A module registering off the game thread (kDataLoaded from a loader thread) is taken; its DovahMenu
// entry is made on the game thread.
const register = host.slice(host.indexOf('        Result ApiRegister('), host.indexOf('        Result ApiUnregister('));
assert(!register.includes('GameThreadOnly(') && register.includes('SyncMenuOnGameThread(gameThread, id);'));
console.log('PASS module registration from any thread');
// Unregistering is taken from any thread too, and the game thread is marked again from a task.
const unregister = host.slice(host.indexOf('        Result ApiUnregister('), host.indexOf('        Result ApiPushJson('));
assert(!unregister.includes('GameThreadOnly(') && unregister.includes('SyncMenuOnGameThread(gameThread, id);'));
assert(host.includes('DovahMenu entries synced on the game thread for module {}'));
// DHUB-69: the game thread is RE::Main's; the kDataLoaded task only logs it beside the thread it ran on.
assert(/kDataLoaded:[\s\S]{0,500}AddTask\(\[\]\(\) \{\s*logger::info\("DovahHub: game thread is \{\} \(RE::Main \{\}, pump \{\}\)/.test(main));
console.log('PASS module unregistration from any thread, game thread marked from a task');
// AddSettings is taken from any thread too; the header says which calls may be.
const addSettings = host.slice(host.indexOf('        Result ApiAddSettings('), host.indexOf('        bool ApiIsOpen()'));
assert(!addSettings.includes('GameThreadOnly(') && addSettings.includes('not the game thread'));
assert(fs.readFileSync('src/api/DovahHub_API.h', 'utf8').includes('Only RegisterModule, UnregisterModule and AddSettings (and from 0.95.0 AddStoryEvent, AddSection and'));
console.log('PASS module settings from any thread');

// The Wayframe carry-over checks each file before copying: copy() with skip_existing fails one
// CopyFileExW per file already there (error 80), on every start. One summary line per start.
{
  const carry = main.slice(main.indexOf('    void CarryOverFromWayframe()'), main.indexOf('    void MigratePortraitFolder()'));
  assert(!carry.includes('copy_options::skip_existing') && !carry.includes('std::filesystem::copy(a_from'));
  assert(carry.indexOf('std::filesystem::exists(target, fileError)') < carry.indexOf('std::filesystem::copy_file(it->path(), target, fileError)'));
  assert(carry.includes('logger::info("DovahHub: carried over from Wayframe: {}", carried);'));
  assert(!main.includes('copy_options::skip_existing'));
  console.log('PASS Wayframe carry-over: existing files skipped before copying, one log line');
}

// Nothing opens DovahHub before a game is loaded: the hotkey, DovahMenu, OpenHub and OpenTab all reach
// OpenView, which refuses at the main menu or a load; OpenTab answers NoSave. The view closes if the
// main menu or a load screen opens while it is up.
{
  const inGame = main.slice(main.indexOf('    bool InGame()'), main.indexOf('    bool OpenView('));
  assert(inGame.includes('g_saveReady.load()') && inGame.includes('player->GetParentCell()') && inGame.includes('RE::MainMenu::MENU_NAME') && inGame.includes('RE::LoadingMenu::MENU_NAME'));
  const open = main.slice(main.indexOf('    bool OpenView('), main.indexOf('    // --- Settings, in Data/SKSE/Plugins/DovahHub.ini'));
  assert(open.indexOf('if (!InGame()) {') > 0 && open.indexOf('if (!InGame()) {') < open.indexOf('g_libraryBookReturn.Cancel();'));
  assert(open.includes('logger::info("DovahHub: open refused: no game loaded yet (main menu or loading)");'));
  const route = main.slice(main.indexOf('    Result OpenRoute('), main.indexOf('    bool CoreRouteAvailable('));
  assert(route.indexOf('!InGame()') < route.indexOf('ExecuteJavaScript') && route.includes('return Result::NoSave;'));
  assert(main.includes("opened while DovahHub was open; closing it"));
  // No view opens except through OpenView.
  assert.equal((main.match(/g_viewApi->Show\(/g) || []).length, 1);
  console.log('PASS no open before a game is loaded; closed when the main menu or a load screen opens');
}

// Magelight 1.7.1's header; DovahHub's page is never a main-menu page (no SetViewMainMenu, no manifest key).
{
  const mlApi = fs.readFileSync('src/host/magelight/MagelightUI_API.h', 'utf8');
  assert(mlApi.includes('Result (*SetViewMainMenu)(ViewId view, bool on);') && mlApi.includes('Result (*SetViewGamepad)(ViewId view, const GamepadConfig* config);'));
  const sources = fs.readdirSync('src', { recursive: true }).filter((f) => /\.(cpp|h|inc)$/.test(f) && !f.endsWith('MagelightUI_API.h'));
  for (const f of sources) assert(!fs.readFileSync('src/' + f, 'utf8').includes('SetViewMainMenu'), f);
  assert(!fs.readdirSync('web').some((f) => /magelight\.json$/i.test(f) && fs.readFileSync('web/' + f, 'utf8').includes('mainMenu')));
  console.log('PASS Magelight 1.7.1 header; no main-menu page');
}
