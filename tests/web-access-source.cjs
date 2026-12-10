// Web access is wired in: the view API is wrapped, replies reach browsers with the menu closed,
// the settings are in the ini and on the Settings tab, and the bridge ships.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const server = fs.readFileSync('src/WebAccess.cpp', 'utf8');
const page = fs.readFileSync('web/index.html', 'utf8');
const pack = fs.readFileSync('scripts/package.ps1', 'utf8');
const build = fs.readFileSync('xmake.lua', 'utf8');
assert.match(main, /auto\* nativeHost = Host::View::Query\(\);\s*CompanionHud::host = nativeHost;\s*g_viewApi = DovahHub::Web::Wrap\(nativeHost\);/,
  'the game and browser relay use the same selected host');
assert(main.includes('bool PageShowing() { return g_isOpen || DovahHub::Web::Clients() > 0; }'));
assert(!main.includes('if (!g_isOpen || !g_viewApi || !g_viewApi->IsValid(g_view)) return;'));
assert(main.includes('void RefreshEverything(Host::View::ViewHandle view)') && main.includes('RefreshEverything(g_view);'));
for (const key of ['WebAccess=', 'WebPort=', 'WebNetwork=', 'WebCode=']) assert(main.includes('<< "' + key + '"'), key);
assert(main.includes('{ "dovahhubSetWebAccess", OnWebSetWebAccess },'));
// A browser can't change web access, close the menu, or draw in the game's 3D view.
for (const name of ['dovahhubSetWebAccess', 'dovahhubClose', 'dovahhubSetPeopleRect', 'dovahhubSavePersonPortrait', 'dovahhubOpenGameMenu']) {
  assert(server.includes('"' + name + '"'), name);
}
assert(server.includes('SO_EXCLUSIVEADDRUSE') && server.includes('wait_until_ready()'));
assert(page.includes('id="setting-web-enabled"') && page.includes('id="setting-web-port"') && page.includes('id="setting-web-network"'));
assert(page.includes('applyWebAccess(payload.web);'));
assert(pack.includes("web-bridge.js"));
// WebAccess.cpp is left out of the glob, built on its own without the pch (DHUB-213 leaves out one more file after it)
assert(/add_files\('src\/\*\*\.cpp\|WebAccess\.cpp[|']/.test(build) && build.includes("add_files('src/WebAccess.cpp', {cxxflags = '/Y-'"));
console.log('PASS web access: view API wrapped, replies reach browsers, settings in the ini and on Settings, bridge packaged');
// In a browser the pad only drives DovahHub while its window is the active one (the game reads it too).
require('node:assert/strict')(require('node:fs').readFileSync('web/controller.js', 'utf8').includes("classList.contains('is-web') && !document.hasFocus()"));
console.log('PASS web access: the pad is ignored while the browser is not the active window');
// The review fixes: no joinable thread left for exit, addresses from the adapter list, one frame per
// update, a browser-only refresh, a cap on browsers, reconnect after a restart, and no studio in a browser.
{
  const assert = require('node:assert/strict');
  const fs = require('node:fs');
  const server = fs.readFileSync('src/WebAccess.cpp', 'utf8');
  const bridge = fs.readFileSync('web/web-bridge.js', 'utf8');
  const page = fs.readFileSync('web/index.html', 'utf8');
  const main = require('./lib/source.cjs').readSource('src/main.cpp');
  // DHUB-156: the old server is deleted once its thread is done, on a thread of its own unless a new one needs the port.
assert(!server.includes('std::thread serverThread') && server.includes('}).detach();') && server.includes('delete old;') && server.includes('std::thread(finish).detach();'));
  assert(server.includes('GetAdaptersAddresses') && !server.includes('getaddrinfo'));
  assert(server.includes('using Frame = std::shared_ptr<const std::string>;') && server.includes('kMaxClients'));
  assert(server.includes('thread_local bool browsersOnly') && main.includes('DovahHub::Web::BrowsersOnly(!g_isOpen);'));
  assert(bridge.includes('source.readyState !== EventSource.CLOSED') && bridge.includes("'That only works in the game.'"));
  assert(page.includes('s_af72945b0b63') && page.includes('function markPortraitsFailed'));
  assert(main.includes('kMaxPortraitTries') && main.includes('file << HexFormId(id) << " !'));
  console.log('PASS web access review fixes: exit-safe thread, cached addresses, shared frames, browser-only refresh, reconnect, no studio in a browser, portrait retries');
}
