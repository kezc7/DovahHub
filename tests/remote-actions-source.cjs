// DHUB-102: phones' actions. Every remote action (a device's core call that changes something, a module's listed action,
// a quick action) goes through one queue the game thread drains only when the game allows it: a save loaded and not
// loading, no game menu open, not in dialogue. One that waits 5 seconds is dropped and the phones are told why. From a
// phone the module relay passes only "settings", the module's listed reads and its listed actions (with the device's
// Actions on, and a confirm tap for "confirm" ones); everything else is refused before the module sees it. Web access
// sets "origin" and "actions", so a page can't. tests/module-registry.cpp covers the lists; tests/web-access.cpp the
// server side; tests/now-browser-check.js the quick actions on the page.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const remote = read('src/hub/Remote.inc'), host = read('src/ModuleHost.cpp'), main = read('src/main.cpp'), web = read('src/WebAccess.cpp'), header = read('src/api/DovahHub_API.h');

const why = remote.slice(remote.indexOf('std::string Why()'), remote.indexOf('void Drain();'));
assert(why.includes('LoadingMenu') && why.includes('DialogueMenu') && why.includes('GameIsPaused()') && why.includes('g_saveReady'), 'not loading, not in dialogue, no game menu open, a save loaded');
assert(remote.includes('constexpr auto kExpiry = std::chrono::seconds(5);') && remote.includes('Ui("{0} didn\'t run: {1} for 5 seconds."'), 'dropped after 5 seconds, and the phone is told why');
assert(/\} else \{\s*break;  \/\/ in order: the rest wait behind it/.test(remote), 'in order');
assert(!/AddTask|AddUITask/.test(remote), 'never AddTask');
assert(main.includes('}, WebDevicesChanged, RemoteImpl::WebCall });'), 'a device\'s core call that changes something goes through the queue');
assert(/if \(!caller\.local && !kBrowserReads\.contains\(name\) && hooks\.remoteCall\)/.test(web), 'this PC\'s browser and reads go straight through');
// The module relay from a phone.
const gate = host.slice(host.indexOf('if (text("origin") == "remote") {'), host.indexOf('Later([token, module, request, sent]() {'));
assert(gate.includes('Modules::JudgeRemote(found->remote, request)') && gate.includes('UiText::Ui("Not allowed from a phone or tablet.")'), 'only listed requests reach the module');
assert(gate.includes('if (!mayAct) return refuse(') && gate.includes('if (listed->confirm && !DovahHub::JsonRead::Value(values, "confirmed", false))'), 'actions need the device\'s Actions on, and a confirm tap when listed so');
assert(gate.includes('Core::RemoteEnqueue(title, device,'), 'and wait in the queue');
assert(gate.includes('values["origin"] = "remote";'), 'the module is told the call came from a phone');
// DHUB-158: remote only for another device; this PC's own browser has any origin it sent taken off.
assert(/if \(caller\.local\) \{\s*call\.erase\("origin"\);\s*\} else \{\s*call\["origin"\] = "remote";\s*\}\s*call\["actions"\] = caller\.actions;/.test(web), 'web access sets origin and actions itself');
// Quick actions and the API.
assert(main.includes('NowImpl::g_quickActions = RemoteImpl::QuickActions;') && remote.includes('"loadout." + std::to_string(loadout.id)'), 'the Now page lists loadouts and modules\' quick actions');
const table = header.slice(header.indexOf('struct DovahHubApi1'), header.indexOf('    };', header.indexOf('struct DovahHubApi1')));
assert(table.indexOf('Result (*SetRemote)(ModuleId module, const char* remoteJson);') > table.indexOf('const char* (*GetLoadoutsJson)(const char* actorKey);'), 'SetRemote is appended after the loadout calls');
assert(host.includes('g_api.SetRemote = &Guarded<&ApiSetRemote>::Call;') && host.includes('manifest.contains("remote")'), 'from the API and from module.json');
console.log('PASS remote actions: one queue drained only when the game allows, dropped after 5 s with why; the relay passes only listed reads and actions from phones');
