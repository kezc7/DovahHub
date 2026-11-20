// DHUB-139: the native side of a page the UI host loads again (Magelight releases hidden views when video memory runs
// short and loads each page again later). One DOM-ready setup per page load on both hosts, the same first-load calls at
// every load, the open again when DovahHub is open, and nothing that shows or focuses the view when it's closed.
// tests/page-reload-browser-check.js loads the real page again with these calls; tests/page-loads.cpp holds the count.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const read = f => fs.readFileSync(f, 'utf8').replace(/\r\n/g, '\n');
const magelight = read('src/host/MagelightView.cpp'), prisma = read('src/host/HostView.cpp');
const gifts = read('src/hub/Gifts.inc'), library = read('src/hub/Library.inc'), main = read('src/main.cpp'), modules = read('web/modules.js');
const body = (text, signature) => {
  const start = text.indexOf(signature);
  assert(start >= 0, signature + ' exists');
  // The body's brace opens a line (a default argument's {} doesn't).
  const open = /\n\s*\{/.exec(text.slice(start));
  let depth = 0;
  for (let i = start + open.index + open[0].length - 1; i < text.length; ++i) {
    if (text[i] === '{') ++depth;
    else if (text[i] === '}' && --depth === 0) return text.slice(start, i + 1);
  }
  throw new Error(signature + ' has no end');
};

// Magelight: ViewReloaded follows ViewDomReady for the same load, so only ViewDomReady runs the setup (the 20 Nov log
// had "DOM ready for view 3" twice at each load again).
const onEvent = body(magelight, 'void OnEvent(const ML::EventData* a_event, void*)');
const reloaded = /case ML::Event::ViewReloaded:([\s\S]*?)break;/.exec(onEvent);
assert(reloaded && !/ready\(|g_domReady/.test(reloaded[1]), 'ViewReloaded runs no DOM-ready setup');
assert(!/case ML::Event::ViewReloaded:\s*case/.test(onEvent) && !/case ML::Event::ViewDomReady:\s*case ML::Event::ViewReloaded/.test(onEvent), 'ViewReloaded never shares ViewDomReady\'s case');
assert(/case ML::Event::ViewDomReady: \{[\s\S]*?ready = g_domReady;[\s\S]*?ready\(a_event->view\);/.test(onEvent), 'ViewDomReady runs it at every load');
assert(/desc\.onDomReady = nullptr;/.test(magelight), 'not also through onDomReady');
assert(/SetViewHibernate\(view, 0\)/.test(magelight), 'the view never hibernates: Magelight only loads it again after a video-memory release');

// PrismaUI: every DOM ready reaches the same callback; it's never dropped after the first.
const prismaReady = body(prisma, 'void OnPrismaDomReady(PrismaView a_view)');
assert(/callback = it->second;[\s\S]*?callback\(a_view\);/.test(prismaReady) && !/erase/.test(prismaReady), 'PrismaUI: each DOM ready runs OnDOMReady');

// OnDOMReady (both hosts): counts the loads on the game thread, the first-load calls every time, then the open again
// when DovahHub is open.
assert(/#include "PageLoads\.h"/.test(main), 'the count is the pure helper the native test holds');
const ready = body(gifts, 'void OnDOMReady(Host::View::ViewHandle view)');
const order = ['g_pageLoads.Loaded(view)', 'PageLoads::AgainLine(', 'window.dovahhubClosed && window.dovahhubClosed();', 'window.dovahhubSetModules && window.dovahhubSetModules(',
  'DovahHub::ModuleHost::SetViewReady(true);', 'RefreshPlayerName(view);', 'RefreshSettings(view, "");', 'ConfigureControllerInput();', 'ReplayOpen(view);'];
let at = ready.indexOf('DovahHub::GameThread::Defer(');
assert(at > 0, 'the setup runs on the game thread');
for (const call of order) {
  const next = ready.indexOf(call, at);
  assert(next > at, 'OnDOMReady: ' + call + ' in order');
  at = next;
}
assert(/if \(!g_isOpen && g_viewApi\) \{\s*g_viewApi->ExecuteJavaScript\(view, "window\.dovahhubClosed/.test(ready), 'closed: the page is told so');
assert(/if \(again && g_isOpen\) \{\s*ReplayOpen\(view\);/.test(ready), 'the open again only for a load again while open');
assert(!/Show\(|TryFocus\(|OpenView\(/.test(ready), 'a page load never shows or focuses the view');

// ReplayOpen sends what OpenView sent, with the screen OpenView was given; it shows and focuses nothing (the view is
// already shown and focused).
const open = body(library, 'bool OpenView(std::string_view a_screen');
assert(/g_isOpen = true;\s*DovahHub::ModuleHost::SetOpen\(true\);\s*g_openScreen = std::string\(a_screen\);\s*g_openFirst = a_first;/.test(open), 'OpenView keeps what it opened for');
assert(open.indexOf('g_openFirst = a_first;') < open.indexOf('first = std::move(a_first)'), 'kept before it is moved');
const replay = body(library, 'void ReplayOpen(Host::View::ViewHandle view)');
assert(/if \(!g_viewApi \|\| !g_isOpen \|\| g_closePending\) \{\s*return;/.test(replay), 'only while open');
assert(/window\.dovahhubOpening\(\{\}\);", EscapeJavaScriptString\(g_openScreen\)\)/.test(replay), 'the same screen');
assert(/window\.dovahhubStoryResume/.test(replay), 'the story resumed');
assert(/if \(g_openFirst\) \{\s*g_openFirst\(view\);/.test(replay) && /RefreshEverything\(view\);/.test(replay), 'the open\'s refresh: the screen\'s, or everything');
assert(!/Show\(|TryFocus\(|SetOpen\(/.test(replay), 'shows and focuses nothing');

// The page: an add-on's tab is only shown while DovahHub is on screen.
assert(/let onScreen = true;/.test(modules), 'on screen until native says closed');
assert(/window\.dovahhubOpening = function \(screen\) \{\s*onScreen = true;/.test(modules) && /onScreen = false;/.test(modules), 'opening and closed set it');
assert(/if \(onScreen && next && next !== activeModuleRoute\) fire\(next, 'tabShown'\);/.test(modules), 'a tab put back while closed is told nothing');
assert(/if \(onScreen && activeModuleRoute === PREFIX \+ entry\.id\) fire\(activeModuleRoute, 'tabShown'\);/.test(modules), 'nor when its files arrive while closed');
console.log('PASS page reload source: one DOM-ready setup per page load on Magelight and PrismaUI, the first-load calls each time, the open again only when open, nothing shown or focused when closed');
