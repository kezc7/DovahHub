// Magelight UI as a second host behind the same view interface.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const view = fs.readFileSync('src/host/MagelightView.cpp', 'utf8');
const host = fs.readFileSync('src/host/HostView.cpp', 'utf8');
const header = fs.readFileSync('src/host/HostView.h', 'utf8');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const tee = fs.readFileSync('src/WebAccess.cpp', 'utf8');
const pad = fs.readFileSync('web/controller.js', 'utf8');
const page = fs.readFileSync('web/index.html', 'utf8');
// Magelight first, PrismaUI otherwise; 1.5.0 or newer.
assert(host.includes('if (auto* magelight = QueryMagelight()) {'));
assert(view.includes('ML::PackVersion(1, 5, 0)') && view.includes('RegisterMod(&desc, &mod)') && view.includes('CreateViewEx(g_mod, &desc, &view)'));
// Listeners reach our code on the game thread through the host's own task post, never SKSE's AddTask inline.
assert(view.includes('g_api->PostGameTask(&RunOnGameThread, call)') && view.includes('RegisterJSListenerEx(a_view, a_name, &Trampoline, listener)'));
assert(!/Trampoline[\s\S]{0,400}AddTask/.test(view));
// DOM ready comes as a game-thread event, not the render-thread callback.
assert(view.includes('desc.onDomReady = nullptr;') && view.includes('case ML::Event::ViewDomReady:'));
// The page keeps Escape, never hibernates, is prepainted; a lost UI mode closes us.
assert(view.includes('SetEscapeCapture(view, true)') && view.includes('SetViewHibernate(view, 0)') && view.includes('SetViewPrepaint(view, true)'));
assert(view.includes('case ML::Event::UIModeExited:') && main.includes('g_viewApi->SetFocusLostListener(OnHostFocusLost);'));
assert(main.includes('IsMenuOpen(g_viewApi ? g_viewApi->FocusMenuName() : Host::View::FOCUS_MENU_NAME)'));
// The pad: read in the input sink, pushed only to the in-game page, presented as a standard gamepad.
assert(main.includes('"XInputGetState"') && main.includes('g_viewApi->PushGamepad(g_view, script.c_str());'));
assert(header.includes('virtual void PushGamepad(ViewHandle, const char*) {}') && tee.includes('real->PushGamepad(a_view, a_json)'));
assert(!tee.includes('Broadcast(a_json)'));
assert(pad.includes('global.__dovahhubPad = function (mask, lt, rt, lx, ly, rx, ry)') && pad.includes('fed.axes = [lx, -ly, rx, -ry]'));
assert(pad.includes('return fed ? [fed] : ownPads ? ownPads() : [];') && !pad.includes("if (typeof navigator.getGamepads !== 'function') {\n    var fed"));
assert(page.includes('id="controller-fact-host"') && main.includes('script += ",\\"host\\":";'));
console.log('PASS magelight: second host behind the view interface, game-thread listeners, escape kept, fed gamepad, host shown in Settings');
