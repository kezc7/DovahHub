// The 25 Nov API review's fixes that a headless test can only read, not run (game, host or Windows calls). Each check
// names its finding; the behaviour itself is covered by talk-state.cpp, together-state.cpp, script-chunks.cpp,
// web-access.cpp, web-pairing.cpp, work-queue.cpp and the now and script-chunks browser checks. Never Skyrim proof.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const talk = read('src/Talk.cpp'), together = read('src/Together.cpp'), magelight = read('src/host/MagelightView.cpp');
const web = read('src/WebAccess.cpp'), selfTest = read('src/SelfTestHost.cpp'), host = read('src/ModuleHost.cpp'), main = read('src/main.cpp');
const surface = read('src/hub/PersonSurface.inc'), skin = read('src/BodySkin.cpp'), settings = read('src/hub/Settings.inc');
const previews = read('src/hub/ModulePreviews.inc'), queue = read('src/WorkQueue.h');
const page = read('web/index.html'), modules = read('web/modules.js'), dropdowns = read('web/dropdowns.js'), card = read('web/card.js');
const heraldry = read('web/heraldry.js'), now = read('web/now.js'), style = read('src/api/MODULE-STYLE.md');

// M1: a record over the cap is trimmed and written, never skipped.
assert(/auto text = store\.Encode\(\);[\s\S]{0,400}text\.size\(\) > kMaxBytes && pass < 8[\s\S]{0,300}store\.FitWithin\(/.test(talk), 'M1: Talk trims before it would skip the record');
assert(/if \(text\.size\(\) > kMaxBytes\) \{[\s\S]{0,200}store\.TrimToFit\(kMaxBytes - 32 \* 1024\)/.test(together), 'M1: Together trims before it would skip the record');

// M2: a big script goes to Magelight in parts; small ones as they are.
assert(/script\.size\(\) <= DovahHub::ScriptChunks::kWhole\) \{\s*g_api->InvokeJS\(a_view, a_script\);/.test(magelight), 'M2: small scripts unchanged');
assert(/DovahHub::ScriptChunks::Split\(script, \+\+sets\)[\s\S]{0,400}for \(const auto& part : parts\) \{\s*g_api->InvokeJS\(a_view, part\.c_str\(\)\);/.test(magelight), 'M2: big ones in parts, in order');
assert(page.indexOf('window.dovahhubChunk = function') > 0 && page.indexOf('window.dovahhubChunk = function') < page.indexOf('<script src="dropdowns.js">'), 'M2: the receiver is in the first inline script');

// M3: quick actions are kept and matched by id, with a pad id; no replaceChildren for them.
const actions = now.slice(now.indexOf('function renderActions'), now.indexOf('function run('));
assert(!actions.includes('replaceChildren') && actions.includes("'now-action-' + key") && actions.includes('button.__nowAction = action'), 'M3: buttons kept, pad ids');

// L1: other devices' frames are filtered; the learned texts go as their own frame so the filter sees the script's name.
assert(/const auto forRemote = Pairing::ForOtherDevices\(script\);[\s\S]{0,300}a_client\.remote \? remoteFrame : shared/.test(web), 'L1: remote clients get the filtered frame');
assert(/Broadcast\(learned\.c_str\(\)\);\s*Broadcast\(a_script\);/.test(web), 'L1: texts and script as two frames');

// L2 and I4.
assert(web.includes('Pairing::Failures failures;') && /failures\.Blocked\(a_req\.remote_addr, now\)/.test(web) && web.includes('failures.Succeed(a_req.remote_addr);'), 'L2: the shared failure budget');
assert(web.includes('next->set_read_timeout(3, 0);') && web.includes('next->set_write_timeout(3, 0);'), 'I4: shorter timeouts');

// L3: the self-test start is inside the registry's call guard; an unregistered module is skipped, not called.
assert(/call\.emplace\(Modules::Modules\(\), next->id\);\s*if \(!\*call\) \{[\s\S]{0,700}return;\s*\}\s*\}\s*try \{\s*next->start\(runJson\.c_str\(\), next->user\);/.test(selfTest), 'L3: Registry::Call around start');

// L4 and L5: no throwing iteration or string() in module loading; each manifest and the file job behind a boundary.
const load = host.slice(host.indexOf('void LoadManifests()'), host.indexOf('void ConnectDovahMenu()'));
assert(!/directory_iterator\(root, error\)\)/.test(load) && !load.includes('.string()') && load.includes('EachEntry(root,') && load.includes('Boundary::Run("an add-on\'s module.json"'), 'L4: manifests');
const files = host.slice(host.indexOf('void OnModuleFiles('), host.indexOf('if (!queued)', host.indexOf('void OnModuleFiles(')));
assert(!files.includes('.string()') && files.includes('EachEntry(dir,') && files.includes('Utf8Path(module->pageDir)') && /if \(!answered\) \{\s*files = Json/.test(files), 'L5: module files always answer');
assert(queue.includes('Boundary::Run("a worker job", job);') && !queue.includes('catch (...)'), 'L5: worker jobs log what they throw');
for (const step of ['CheckServedWebDirectory();', 'DovahHub::ModuleHost::LoadManifests();', 'DetectModules();', 'DovahHub::ModuleHost::LogSuite();', 'DovahHub::ModuleHost::ConnectDovahMenu();']) {
  assert(new RegExp('Boundary::Run\\("[^"]+", \\[\\]\\(\\) \\{ ' + step.replace(/[.*+?^${}()|[\]\\]/g, '\\$&') + ' \\}\\);').test(main), 'L4: startup step on its own: ' + step);
}

// L6: the creature cache is keyed by who, race and skin.
assert(surface.includes('using CreatureKey = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>;') &&
  /const CreatureKey creatureKey\{ a_formId, race->GetFormID\(\), skin \? skin->GetFormID\(\) : 0u \};/.test(surface) && !surface.includes('g_creatureCopies->find(a_formId)'), 'L6: cache key');

// L7: links left on the live actor count against reuse.
assert(skin.includes('return shared + liveRoots + otherRoots + liveLeft;') && /liveObjects\.contains\(skin->bones\[i\]\)\) \{\s*\+\+liveLeft;/.test(skin) && /liveTransforms\.contains\(skin->boneWorldTransforms\[i\]\)\) \{\s*\+\+liveLeft;/.test(skin), 'L7: live leftovers counted');

// L8: an Actions change is pushed to that device's streams, and the Now page re-renders.
assert(/SetDeviceActions[\s\S]{0,900}a_client\.remote && a_client\.device == a_id \? frame : Frame\{\}/.test(web) && now.includes('window.dovahhubCanActChanged = function'), 'L8');

// L9: the temp INI is flushed before the move.
assert(/::FlushFileBuffers\(written\)[\s\S]{0,500}::MoveFileExW\(temp\.c_str\(\), path\.c_str\(\)/.test(settings), 'L9: flushed, then moved');

// L10: overlapping card draws stop once overtaken; withArms is a parameter.
assert((card.match(/if \(serial !== drawSerial\) return false;/g) || []).length === 3 && !card.includes('withArms = false;') && card.includes("draw({ withArms: false })"), 'L10');

// L11: add-on markup upgraded, open validated, MODULE-STYLE documents v3.
assert(/setHTML\(entry\.body, pageBody\(files\.html\)\);[\s\S]{0,400}querySelectorAll\('button\[data-choice\]'\)\.forEach[\s\S]{0,120}DovahHubChoices\.upgrade\(button\)/.test(modules), 'L11: upgrade after insert');
assert(dropdowns.includes('if (!(owner instanceof Element) ||') && dropdowns.includes("return choice && typeof choice === 'object';"), 'L11: open validates');
assert(style.includes('window.DovahHubChoices.version >= 3') && style.includes('DovahHubChoices.create()') && style.includes('DovahHubChoices.upgrade(button)'), 'L11: docs');

// L12: close and save-change run each step on its own; input paused first.
const closed = page.slice(page.indexOf('window.dovahhubClosed = function'), page.indexOf('window.dovahhubSaveEpoch = 0;'));
assert(closed.indexOf("step('pause input'") > 0 && closed.indexOf("step('pause input'") < closed.indexOf("step('overlays'") && !/\n\s*if \(window\.dovahhub\w+\) window\.dovahhub\w+\(\);/.test(closed), 'L12: close');
const changing = page.slice(page.indexOf('window.dovahhubSaveChanging = function'), page.indexOf('window.dovahhubOpening = function'));
assert(changing.includes("step('atlas', window.dovahhubAtlasReset);") && !/\n\s*if \(window\.dovahhub\w+\) window\.dovahhub\w+\(\);/.test(changing), 'L12: save change');
assert(/try \{[\s\S]{0,300}\} catch \(error\) \{[\s\S]{0,200}\}\s*\/\/ API review L12[^\n]*\n\s*if \(changing\) changing\.apply\(this, args\);/.test(heraldry), 'L12: heraldry wrapper');
assert(/try \{\s*if \(typeof closed === 'function'\) closed\(\);\s*\} finally \{/.test(modules), 'L12: modules wrapper');

// L13: malformed rows are left out.
assert(modules.includes("if (!row || typeof row !== 'object') return;"), 'L13: modules');

// I2, I6, I7.
assert(/logger::warn\("DovahHub: web call failed: \{\}", e\.what\(\)\);\s*\} catch \(\.\.\.\) \{/.test(web), 'I2');
assert(/IsSaneScreenValue\(box\.w\) && IsSaneScreenValue\(box\.h\) &&\s*IsSaneScreenValue\(box\.viewW\) && IsSaneScreenValue\(box\.viewH\);/.test(previews), 'I6');
assert(modules.includes('Inline on*= handlers stay as written'), 'I7');

console.log('PASS API review (25 Nov): M1 trims instead of skipping, M2 parts, M3 kept buttons, L1 filtered frames, L2 budget, L3 call guard, L4/L5 safe module loading and startup steps, L6 cache key, L7 live links, L8 live Actions, L9 flush, L10 draw serial, L11 add-on dropdowns, L12 step-isolated resets, L13 rows, I2, I4, I6, I7');
