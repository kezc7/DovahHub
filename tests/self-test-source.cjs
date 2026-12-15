// DHUB-74: the suite self-test, wired end to end: the header's three calls behind 0.98.0, the table, the run in the game
// (DovahHub's own checks first, a turn at a time, the time-out, its own log file in the SKSE folder, every line also in
// DovahHub.log), the INI switch that hides it from players, the question before it runs, and the page's checks.
const fs = require('node:fs'), assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const header = read('src/api/DovahHub_API.h'), host = read('src/ModuleHost.cpp'), main = read('src/main.cpp'), web = read('src/WebAccess.cpp');
const runner = read('src/SelfTest.h'), run = read('src/SelfTestHost.cpp'), checks = read('src/SelfTestChecks.cpp');
const page = read('web/index.html'), modules = read('web/modules.js'), xmake = read('xmake.lua');

// The header: appended after ReleasePreview, in the proposal's order, behind 0.98.0.
const table = header.slice(header.indexOf('struct DovahHubApi1'), header.indexOf('    };', header.indexOf('struct DovahHubApi1')));
let last = table.indexOf('(*ReleasePreview)(');
for (const call of ['RegisterSelfTest', 'ReportSelfTestStep', 'FinishSelfTest']) {
  const at = table.indexOf('(*' + call + ')(');
  assert(at > last, call + ' is appended after ReleasePreview, in order');
  last = at;
}
assert(table.includes('Result (*RegisterSelfTest)(ModuleId module, SelfTestStartFn start, void* user);'));
assert(table.includes('Result (*ReportSelfTestStep)(ModuleId module, const char* stepJson);'));
assert(table.includes('Result (*FinishSelfTest)(ModuleId module);'));
assert(header.includes('using SelfTestStartFn = void (*)(const char* runJson, void* user);'), 'the proposal\'s callback type');
assert(header.includes('kHostWithSelfTest = 9800;') && header.includes('kSelfTestTimeoutSeconds = 180;'));
assert(/inline bool HasSelfTest\(const DovahHubApi1\* api\)\s*\{\s*return api && api->hostVersionNumber >= kHostWithSelfTest && api->RegisterSelfTest && api->ReportSelfTestStep &&\s*api->FinishSelfTest;/.test(header));
assert(header.includes('SELFTEST <module id> <step> PASS|FAIL|SKIP <detail>') && header.includes('SELFTEST <module id> DONE pass=N fail=N skip=N ms=N'));

// The table; an unregistered module's test goes with it.
for (const call of ['RegisterSelfTest', 'ReportSelfTestStep', 'FinishSelfTest']) assert(host.includes('g_api.' + call + ' = &Guarded<&Api' + call + '>::Call;'), call + ' is in the table');
assert(/if \(result == Result::Ok\) \{\s*SelfTestHost::Forget\(a_module\);/.test(host), 'UnregisterModule forgets its test');
assert(/Result ApiRegisterSelfTest[\s\S]{0,200}if \(!module\) return Result::InvalidModule;/.test(host), 'only a registered module');

// The run: DovahHub's own checks first, the rest by name; a turn at a time; the time-out.
assert(runner.includes('if (a_host.start) _queue.insert(_queue.begin(), a_host);'), 'DovahHub\'s own checks first');
assert(runner.includes('inline constexpr std::int64_t kTimeoutMs = 180 * 1000;'));
// DHUB-114: and not once its turn is over and waiting for the menu check.
assert(runner.includes('if (!_running || !_current || _current->id != a_module || _closing) return Status::NotReady;'), 'only the module whose turn it is');
// Its own file in the SKSE log folder, flushed line by line; every line in DovahHub.log too.
assert(run.includes('"DovahSuite-SelfTest-" + runId + ".log"') && run.includes('SKSE::log::log_directory()'));
assert(/void WriteLine\(const std::string& a_line\)\s*\{\s*logger::info\("\{\}", a_line\);[\s\S]{0,200}g_file << a_line << '\\n';\s*g_file\.flush\(\);/.test(run), 'each line to DovahHub.log and flushed to the file');
assert(run.includes('next->start(runJson.c_str(), next->user);') && run.includes('{ "hubOpen", ModuleHost::IsOpen() }'), 'start(runJson) with the documented keys');
assert(/std::string Start\(\)\s*\{\s*if \(!g_enabled\.load\(\)\) return "off";/.test(run), 'never runs while switched off');
// DHUB-193: every 100 ms on the timer thread while the run is on.
assert(/Timer::Shared\(\)\.Every\(std::chrono::milliseconds\(100\), \[own\]\(\) \{\s*if \(!g_ticking\.load\(\)\) \{[\s\S]{0,120}\}\s*GameThread::Defer\(\[\]\(\) \{ Tick\(\); \}\);/.test(run), 'the ticker posts each tick to the game thread');

// The INI switch: off by default, read from [Debug] bSelfTest, written back so saving settings keeps it.
// (DHUB-76 moved the [Debug] keys to src/DebugSettings.h; tests/debug-settings.cpp checks the round trip.)
const debug = read('src/DebugSettings.h');
assert(debug.includes('bool selfTest = false;') && debug.includes('key == "bselftest" ? &a_out.selfTest'));
assert(debug.includes('"bSelfTest=" + (a_values.selfTest ? "1" : "0")') && main.includes('<< DovahHub::DebugSettings::Section(g_settings.debug)'));
assert(main.includes('DovahHub::DebugSettings::ReadKey(key, value, loaded.debug)'));
assert(main.includes('DovahHub::SelfTestHost::SetEnabled(g_settings.debug.selfTest);'));
assert(main.includes('script += ",\\"selfTest\\":";'), 'Settings gets the run\'s state');
for (const name of ['dovahhubSelfTestRun', 'dovahhubSelfTestPage']) {
  assert(main.includes('{ "' + name + '", OnWeb' + name.replace('dovahhub', '') + ' },'), name + ' is a page listener');
  assert(web.includes('"' + name + '"'), name + ' is in-game only (not from a browser)');
}

// DovahHub's own checks read the game's state back after each step.
for (const step of ['"thread"', '"pump"', '"preview.records"', '"preview.request"', '"preview.show"', '"preview.coat"', '"preview.capture"', '"preview.release"', '"tabs.leave"']) {
  assert(checks.includes(step), 'DovahHub checks ' + step);
}
assert(checks.includes('LookupForm<RE::TESRace>(0x131FD, "Skyrim.esm")'), 'a vanilla horse from the load order');
// DHUB-112 (the first Beta set 2 run): tabs.leave asks only that nothing is drawn over Settings (a copy kept hidden for a quick
// return is fine); a capture waits for its box on screen and a failure says why.
assert(/WaitFor\(a_turn, 3000, \[\]\(\) \{ return !Core::ReadSelfTestSurface\(0, \{\}\)\.onScreen; \}/.test(checks), 'tabs.leave: nothing drawn over Settings');
assert(/return Core::ReadSelfTestSurface\(handle, \{\}\)\.onScreen; \}, \[a_turn\]\(bool\) \{ Capture\(a_turn\); \}/.test(checks), 'the capture waits for its box on screen');
assert(checks.includes('"the capture failed: " + why'), 'a failed capture says why');
const surfaceSrc = require('./lib/source.cjs').readSource('src/hub/PersonSurface.inc');
assert(surfaceSrc.includes('FailCapture(failed, "not taken in 600 frames: " + CaptureNotReadyReason());') && !/FinishModuleCapture\([^)]*"failed"\)/.test(surfaceSrc), 'a capture that never happens names why, never just "failed"');
assert(/if \(g_portraitRequest\.pending\) \{\s*\/\/[^\n]*\n\s*FailCapture\(g_portraitRequest, "a newer picture was asked for before it was taken"\);/.test(surfaceSrc.replace(/\r\n/g, '\n')), 'a module capture replaced by a portrait request is answered too');
assert(page.includes("if (module === 'dovahhub') window.dovahhubBringIntoView(frame);") && modules.includes("if (was && !selfTestStage.hidden && window.dovahhubBringIntoView) window.dovahhubBringIntoView(selfTestStage);") &&
       !/scrollIntoView\(/.test(page.slice(page.indexOf('window.dovahhubBringIntoView = function'), page.indexOf('window.dovahhubModulePreviewShow = function'))), 'the self-test box is brought into view, scrolling only its own panel');
// 0.99.0: after the tab sweep, a turn of its own: the new records read back, the wheel slices, GetMapPinsJson, Now, the
// devices and the API (native, changing nothing), then the Map pan and the Ledger page.
const core = require('./lib/source.cjs').readSource('src/hub/Core.inc').replace(/\r\n/g, '\n');
assert((checks.match(/Features\(a_turn\);/g) || []).length === 2 && !/Step\("tabs\.leave"[\s\S]{0,300}Done\(a_turn\);\s*\}\);\s*\}\);/.test(checks), 'the 0.99.0 turn follows the tab sweep, open or not');
for (const step of ['"loadouts.record"', '"loadouts.wheel"', '"ledger.record"', '"atlas.record"', '"atlas.pins"', '"now.snapshot"', '"remote.devices"', '"api"']) {
  assert(core.includes('add(' + step), 'DovahHub checks ' + step);
}
assert(/std::string SelfTestFeaturesJson\(\)[\s\S]*?Decode\(text, back\) && DovahHub::Loadouts::Encode\(back\) == text/.test(core), 'a record reads back the same');
assert(!/SelfTestFeaturesJson[\s\S]{0,6000}(Start\(|SetLayer\(|RevokeDevice|SetDeviceActions|EquipLoadout)/.test(core.slice(core.indexOf('std::string SelfTestFeaturesJson()'), core.indexOf('std::string SelfTestFeaturesJson()') + 6000)), 'and changes nothing');
assert(page.includes("ask.kind === 'features' ? selfTestFeatures()") && page.includes("step: 'atlas.pan'") && page.includes("step: 'ledger.page'"), 'the page times the Map pan and opens the Ledger');
assert(checks.includes('PngSize(path)') && checks.includes('width == kCaptureSide && height == kCaptureSide'), 'the PNG is read back');
assert(checks.includes('Core::ReadSelfTestSurface(handle, kCoat)') && main.includes('if (!wanted.empty() && diffuse && norm(diffuse) == wanted) ++out.matching;'), 'the coat is read from the shown copy');
assert(!/AddTask|AddUITask/.test(run + checks), 'game work through the pump only');

// The page: hidden unless switched on, a question first, the box on screen, the page's own checks.
assert(page.includes('<div class="wf-suite wf-selftest" id="selftest" hidden>'), 'hidden until native says it\'s on');
assert(modules.includes('selfTest.hidden = !state.enabled;'));
assert(/dovahhubConfirm\(\{ text: DovahHubI18n\.phrase\('This changes the current save\. Use a save you can throw away\.'\)/.test(modules), 'asked first');
assert(/asked\.then\(function \(yes\) \{\s*if \(!yes\) return;/.test(modules), 'nothing runs on No');
assert(page.includes("if (module === 'dovahhub') return document.querySelector('[data-route-panel=\"settings\"]');"), 'DovahHub\'s preview box is on Settings');
assert(page.includes('window.dovahhubSelfTestAsk = function (ask) {') && page.includes("['people',") && page.includes("['character',"));
assert(/target\('dhub-self-test-tests'\)[\s\S]{0,300}after_build/.test(xmake), 'the native tests run after every build');
console.log('PASS self-test wired: the header\'s 3 calls behind 0.98.0, the table, DovahHub first then by name, the time-out, its own log file and DovahHub.log, bSelfTest off by default, the question, in-game only, and DovahHub\'s own checks');
