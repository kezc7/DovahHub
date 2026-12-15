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
const lifecycle = read('src/hub/Lifecycle.inc');

const why = remote.slice(remote.indexOf('std::string Why()'), remote.indexOf('void Drain();'));
assert(why.includes('LoadingMenu') && why.includes('DialogueMenu') && why.includes('GameIsPaused()') && why.includes('g_saveReady'), 'not loading, not in dialogue, no game menu open, a save loaded');
assert(remote.includes('constexpr auto kExpiry = std::chrono::seconds(5);') && remote.includes('Ui("{0} didn\'t run: {1} for 5 seconds."'), 'dropped after 5 seconds, and the phone is told why');
assert(/\} else \{\s*break;  \/\/ in order: the rest wait behind it/.test(remote), 'in order');
assert(!/AddTask|AddUITask/.test(remote), 'never AddTask');
const drain = remote.slice(remote.indexOf('void Drain()\n'), remote.indexOf('void Revert()'));
assert(/if \(!SameSave\(job\.generation\)\) \{\s*stale\.push_back/.test(drain), 'stale jobs leave the queue even while the game is busy');
assert(/for \(std::size_t i = 0; i < ready\.size\(\); \+\+i\) \{\s*auto& job = ready\[i\];\s*if \(!SameSave\(job\.generation\) \|\| !g_saveReady\.load\(\)\)/.test(drain), 'check again when a job is taken out of the queue');
// DHUB-268: the game is asked again before each action after the first (the one before may have opened a menu); the
// rest go back to the front of the queue in order. One that throws, or a module gone since the tap, is told "didn't work".
assert(/if \(i > 0 && !Why\(\)\.empty\(\)\) \{\s*const std::lock_guard lock\{ mutex \};\s*for \(auto back = ready\.size\(\); back-- > i;\) jobs\.push_front\(std::move\(ready\[back\]\)\);\s*break;/.test(drain), 'each action waits for the game to be free again');
assert(drain.includes('if (!DovahHub::Boundary::Run("a phone action", job.run)) Tell(false, DovahHub::Ui("{0} didn\'t work.", job.title));'), 'an action that throws is told');
assert(remote.includes('if (!found || !found->onRequest) { Tell(false, DovahHub::Ui("{0} didn\'t work.", title)); return; }') &&
  remote.includes('if (!call) { Tell(false, DovahHub::Ui("{0} didn\'t work.", title)); return; }') && !remote.includes('!call ? nullptr'), 'a module gone since the tap is never "done"');
assert(web.includes('call["saveGeneration"] = hooks.saveGeneration();') &&
  /Value\(call, "saveGeneration",[^\n]*\n\s*const bool queued = Core::RemoteEnqueue\(generation,/.test(host) &&
  main.includes('RemoteImpl::Enqueue(a_generation,'), 'a queued module action carries the generation stamped at HTTP receipt');
assert(remote.includes('Value(request, "saveGeneration", RequestGeneration())') &&
  /\[id, mayAct, device, confirmed, generation, shown\]\(\) \{\s*if \(!SameSave\(generation\)/.test(remote) &&
  remote.includes('Enqueue(generation, name, device') && remote.includes('Enqueue(generation, title, device'), 'a deferred quick action retains the original generation');
assert(drain.indexOf('now - job.queued >= kExpiry') > 0 && drain.indexOf('now - job.queued >= kExpiry') < drain.indexOf('ready.push_back'),
  'a late drain expires a job even when the game has just become available');
assert(/for \(std::size_t i = 0; i < ready\.size\(\); \+\+i\)[^]*?steady_clock::now\(\) - job.queued >= kExpiry[^]*?continue;[^]*?job.run/.test(drain),
  'a second job cannot run after the first has exhausted its deadline');
const revertReady = lifecycle.match(/"save not ready", Phase::Revert, (\d+),/);
const revertEpoch = lifecycle.match(/"save epoch moved on", Phase::Revert, (\d+),/);
const newGameReady = lifecycle.match(/"save ready", Phase::NewGame, (\d+),/);
const newGameEpoch = lifecycle.match(/"save epoch moved on", Phase::NewGame, (\d+),/);
assert(Number(revertReady[1]) < Number(revertEpoch[1]) && Number(newGameEpoch[1]) < Number(newGameReady[1]),
  'an intake cannot observe a new generation with the previous save still ready');
const drop = remote.slice(remote.indexOf('void DropForSaveChange'), remote.indexOf('std::string Why()'));
assert(drop.includes('Tell(false, message);') && drop.includes('if (a_job.drop) a_job.drop(message);'), 'a cancelled job shows a result and settles any module callback');
assert(main.includes('}, WebDevicesChanged, RemoteImpl::WebCall, RemoteImpl::RequestGeneration, DovahHub::ModuleHost::RejectPageCall });'), 'a device\'s core call that changes something goes through the queue');
assert(/if \(!caller\.local && !kBrowserReads\.contains\(name\) && hooks\.remoteCall\)/.test(web), 'this PC\'s browser and reads go straight through');
// The module relay from a phone.
const gate = host.slice(host.indexOf('if (text("origin") == "remote") {'), host.indexOf('Later(DovahHub::SaveLifecycle::Lifecycle().ForSaveOr([token, module, request, sent]() {'));
assert(gate.includes('Modules::JudgeRemote(found->remote, request)') && gate.includes('UiText::Ui("Not allowed from a phone or tablet.")'), 'only listed requests reach the module');
assert(gate.includes('if (!mayAct) return refuse(') && gate.includes('if (listed->confirm && !DovahHub::JsonRead::Value(values, "confirmed", false))'), 'actions need the device\'s Actions on, and a confirm tap when listed so');
assert(gate.includes('Core::RemoteEnqueue(generation, title, device,'), 'and wait in the queue');
assert(gate.includes('values["origin"] = "remote";'), 'the module is told the call came from a phone');
// DHUB-158: remote only for another device; this PC's own browser has any origin it sent taken off.
assert(/if \(caller\.local\) \{\s*call\.erase\("origin"\);\s*\} else \{\s*call\["origin"\] = "remote";\s*\}\s*call\["actions"\] = caller\.actions;/.test(web), 'web access sets origin and actions itself');
// Quick actions and the API.
assert(main.includes('NowImpl::g_quickActions = RemoteImpl::QuickActions;') && remote.includes('"loadout." + std::to_string(loadout.id)'), 'the Now page lists loadouts and modules\' quick actions');
const table = header.slice(header.indexOf('struct DovahHubApi1'), header.indexOf('    };', header.indexOf('struct DovahHubApi1')));
assert(table.indexOf('Result (*SetRemote)(ModuleId module, const char* remoteJson);') > table.indexOf('const char* (*GetLoadoutsJson)(const char* actorKey);'), 'SetRemote is appended after the loadout calls');
assert(host.includes('g_api.SetRemote = &Guarded<&ApiSetRemote>::Call;') && host.includes('manifest.contains("remote")'), 'from the API and from module.json');
// DHUB-199 review: a quick action carries the save the phone's Now page showed, and one for another save is refused.
{
  const nowNative = read('src/NowImpl.cpp'), nowPage = read('web/now.js'), remote = read('src/hub/Remote.inc');
  // DHUB-208: a confirmed tap goes with the save its sheet was opened for.
  assert(nowPage.includes("function currentSave() { return typeof state.save === 'number' ? state.save : 0; }") && nowPage.includes('run(confirmAction, true, confirmSave)'), 'DHUB-208: a confirmed tap carries its own save');
  assert(nowNative.includes('Json snapshot = { { "available", true }, { "save", DovahHub::SaveLifecycle::Lifecycle().Epoch().load() } };'), 'the Now snapshot names its save');
  assert(/const save = typeof forSave === 'number' \? forSave : currentSave\(\);\s*window\.dovahhubRemoteAction\(JSON\.stringify\(\{ id: action\.id, confirmed: !!confirmed, save: save \}\)\);/.test(nowPage), 'a tap sends it back');
  assert(/const auto shown = DovahHub::JsonRead::Value\(request, "save", std::uint64_t\{ 0 \}\);[\s\S]{0,200}if \(!SameSave\(generation\) \|\| \(shown != 0 && shown != generation\) \|\| !g_saveReady\.load\(\)\)/.test(remote), 'a tap for another save is refused');
}
console.log('PASS remote actions: one queue drained only when the game allows, dropped after 5 s with why; the relay passes only listed reads and actions from phones');
