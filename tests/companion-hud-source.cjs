const assert = require('node:assert/strict');
const fs = require('node:fs');
const read = path => fs.readFileSync(path, 'utf8');

const native = read('src/hub/CompanionHud.inc');
const host = read('src/host/MagelightView.cpp');
const view = read('src/host/HostView.h');
const settings = read('src/hub/Settings.inc');
const main = read('src/main.cpp');
const wardrobe = read('src/hub/Wardrobe.inc');
const life = read('src/hub/Lifecycle.inc');
const pack = read('scripts/package.ps1');

assert.match(view, /SupportsHudView\(\) const \{ return false; \}/, 'host fallback has no passive view');
assert.match(host, /CreateHudView[^]*desc\.clickThrough = true;[^]*desc\.layer = ML::Layer::Hud;/,
  'Magelight creates a click-through HUD tier separate from the main view');
assert.match(host, /a_event->view == g_hudView\.load\(\)[^]*case ML::Event::ViewDomReady:[^]*g_hudDomReady\(a_event->view\)/,
  'the HUD gets its own DOM-ready callback');
assert(main.includes('{ "dovahhubSetCompanionHud", OnWebSetCompanionHud }'), 'the main page sends the toggle to Settings');
assert(native.includes('host->ExecuteJavaScript(view, script.c_str())') && !native.includes('g_viewApi'),
  'HUD updates go directly to the native host, outside the browser relay');
assert.match(settings, /bool companionHud = false;/, 'older INIs default to Off');
assert.match(settings, /key == "CompanionHUD"[^]*loaded\.companionHud = value == "true" \|\| value == "1"/, 'the INI reloads the toggle');
assert.match(settings, /"CompanionHUD=" << \(g_settings\.companionHud \? "true" : "false"\)/, 'the INI writes the toggle');
assert.match(settings, /if \(!saved\) g_settings\.companionHud = before;/, 'a failed save restores the previous setting');
assert.match(wardrobe, /GameThread::Defer[^]*CompanionHud::Tick\(g_settings\.companionHud\)/, 'vitals are polled through the game-thread pump');
assert.match(native, /if \(!a_enabled \|\| !Available\(\) \|\| !CanShow\(\)\)[^]*const auto rows = Snapshot\(player\)/,
  'disabled and blocked states skip the actor scan');
for (const guard of ['g_saveReady.load()', 'g_isOpen', 'g_closePending', 'HasAnyFocus()', 'IsShowingMenus()', 'GameIsPaused()',
  'LoadingMenu::MENU_NAME', 'MainMenu::MENU_NAME', 'DialogueMenu::MENU_NAME', 'Console::MENU_NAME', 'UsesMenuContext()']) {
  assert(native.includes(guard), 'visibility guard: ' + guard);
}
assert.match(life, /"Companion HUD"[^\n]*Phase::PreLoad[\s\S]{0,200}GameThread::Defer\(CompanionHud::Hide\)/, 'loading hides the overlay');
assert.match(native, /g_characterGeneration\.load\(\)[^]*Hide\(\);[^]*LoadPortraitMetadata\(\)/, 'a new save refreshes portraits');
assert.match(native, /actor->Is3DLoaded\(\) && !actor->IsDead\(\) && InPlayerParty\(actor\)/, 'loaded, living followers use existing party rules');
assert(native.includes('CachedAutoPortraitNameFor(actor)') && !native.includes('GetInventory('), 'the HUD uses saved portraits without inspecting inventory');
assert(native.includes('DovahHub::Pictures::RequestImage'), 'missing images can use the existing bounded file reader');
assert(pack.includes("'companion-hud.html'"), 'the passive page ships with the Hub');
// DHUB-201 review: the strip leaves the screen at once when a load or a fade starts (the host's hide is any-thread; the
// pump may not run during the load), the page-ready clear runs on the game thread, the strip stays off over a fade or
// the death camera, and the page takes a big script in parts (a portrait sent as data is one).
assert(/void HideNow\(\)\s*\{\s*const auto shown = view\.load\(\);\s*if \(host && visible\.load\(\) && shown != Host::View::INVALID_VIEW_HANDLE\) host->Hide\(shown\);/.test(native), 'HideNow hides the view at once');
assert(/a_event->menuName == RE::LoadingMenu::MENU_NAME \|\| a_event->menuName == RE::FaderMenu::MENU_NAME\) HideNow\(\);/.test(native), 'a load or a fade hides it at once');
assert(/CompanionHud::HideNow\(\);[^\n]*\n\s*DovahHub::GameThread::Defer\(CompanionHud::Hide\);/.test(read('src/hub/Lifecycle.inc')), 'before a load: at once, then the rest on the game thread');
assert(/void OnDomReady\(Host::View::ViewHandle\)\s*\{\s*DovahHub::GameThread::Defer\(\[\]\(\) \{ lastSnapshot\.clear\(\); \}\);/.test(native), 'the page-ready clear runs on the game thread');
assert(native.includes('ui->IsMenuOpen(RE::FaderMenu::MENU_NAME)') && native.includes('player->IsDead()'), 'not over a fade or the death camera');
assert(native.includes('std::atomic<Host::View::ViewHandle> view{'), 'the view handle is read across threads');
const hudPage = read('web/companion-hud.html');
assert(hudPage.indexOf('window.dovahhubChunk = function') > 0 && hudPage.indexOf('window.dovahhubChunk = function') < hudPage.indexOf("const list = document.getElementById('companions');"), 'the HUD page takes a script in parts');
assert(!/g_hudView\.load\(\)\) \{\s*g_api->InvokeJS/.test(host), 'the HUD view gets parts like any view');
console.log('PASS Companion HUD: separate passive view, local saved toggle, game-thread updates, save and menu guards, cached portraits and packaging');
