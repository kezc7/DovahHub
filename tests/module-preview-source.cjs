// DHUB-51: module creature previews, wired end to end: the header's calls, the table, native's page handlers, the
// page's mod.requestPreview / showPreview / capturePreview, and the rules that keep them safe (never freed, game
// thread, one capture at a time, the module's own folder, overrides only on copies built from records).
const fs = require('node:fs'), assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const header = read('src/api/DovahHub_API.h'), host = read('src/ModuleHost.cpp'), main = read('src/main.cpp'), creature = read('src/CreaturePreview.cpp');
const page = read('web/index.html'), modules = read('web/modules.js'), style = read('src/api/MODULE-STYLE.md'), rules = read('src/ModulePreviews.h');

// The header: appended at the end of the table, behind 0.97.7.
const CALLS = ['RequestPreview', 'ShowPreview', 'HidePreview', 'CapturePreview', 'GetCaptureStatus', 'GetCapturePath', 'ReleasePreview'];
const table = header.slice(header.indexOf('struct DovahHubApi1'), header.indexOf('    };', header.indexOf('struct DovahHubApi1')));
let last = table.indexOf('(*GameThreadId)()');
for (const call of CALLS) {
  const at = table.indexOf('(*' + call + ')(');
  assert(at > last, call + ' is appended after GameThreadId, in order');
  last = at;
}
assert(header.includes('kHostWithPreviews = 9707;') && /inline bool HasPreviews\(const DovahHubApi1\* api\)/.test(header), 'HasPreviews behind 0.97.7');
assert(header.includes('using PreviewHandle = std::uint32_t;') && /enum class CaptureStatus : std::int32_t\s*\{\s*Pending = 0,\s*Saved = 1,\s*Failed = 2,\s*Unknown = 3,/.test(header), 'handles and capture states');

// The table serves every call; the game-thread ones refuse off it.
for (const call of CALLS) assert(host.includes('g_api.' + call + ' = &Guarded<&Api' + call + '>::Call;'), call + ' is in the table');
for (const call of ['RequestPreview', 'ShowPreview', 'HidePreview', 'CapturePreview', 'ReleasePreview']) {
  assert(host.includes('GameThreadOnly("' + call + '")'), call + ' is game thread only');
}

// Native: the page's three calls, one surface, copies kept, captures in the module's own folder.
for (const name of ['dovahhubRequestModulePreview', 'dovahhubLoadModulePreview', 'dovahhubCaptureModulePreview']) {
  assert(main.includes('{ "' + name + '", OnWeb' + name.replace('dovahhub', '') + ' },'), name + ' is a page listener');
}
const block = main.slice(main.indexOf('// ---- DHUB-51: module creature previews'), main.indexOf('    // The page\'s 3D hole on hosts that cut it themselves'));
assert(block.length > 2000, 'the module previews section');
// Nothing here frees a copy by hand: copies built from records go only through PreviewLifetime.h's cache (DHUB-77,
// tests/preview-lifetime-source.cjs), and copies of live 3D stay in LoadPersonBody's retained copies.
assert(!/\berase\(|\.reset\(\)|delete\s/.test(block), 'no preview copy is freed by hand');
assert(block.includes('g_moduleRecordCopies->Put(key, a_entry.module, copy, sharedLinks == 0, SteadyMs());'), 'record copies are kept per module and look');
assert(block.includes('BeginPerson(std::move(copy), true, logId);') && block.includes('g_person.creature = true;'), 'record copies go on the person surface as creatures');
assert(block.includes('if (!(g_liveBodyPreviews.load() && LoadPersonBody(formId))) LoadPersonHead(formId);'), 'an actor goes through the same live/record path as previewActor');
assert(block.includes('kFaceGenHead') && block.includes('copies built from records "\n                             "are for creatures'), 'records only for creatures');
assert(block.includes('if (g_portraitRequest.pending) return Result::Busy;') && block.includes('if (g_modulePreviewShown != a_handle || !PersonShown()) return Result::NotReady;'), 'one capture at a time, of the preview shown');
// DHUB-240: the pictures folder for DovahHub's own and API 1.1 modules' captures, the view folder for API 1.0's
// (tests/module-captures-source.cjs has the rest).
assert(main.includes('path = DovahHub::Core::CaptureFile(request.moduleTicket);'), 'captures go to the file the ticket names');
assert(rules.includes('item.path = "modules/" + a_module + (a_inPictures ? "/" : "/captures/") + std::to_string(ticket) + ".png";'), 'in the module\'s own folder');
assert(main.includes('CropAndScale(rgba, width, height, crop, outW, outH)') && main.includes('(never scaled up)'), 'cropped and scaled down only');
assert(main.includes('        g_person = PersonState{};\n        if (g_personSlot == 0) g_modulePreviewShown = 0;'), 'clearing the surface clears the shown handle (DHUB-229: a face slot has none)');
assert(main.includes('DovahHub::GameThread::Defer([]() { DropModulePreviews("DovahHub closed"); });') && block.includes('void SyncModulePreviews()'), 'handles dropped on close and on load');
assert(main.includes('if (a_request.moduleTicket) {\n            FinishModuleCapture(a_request, false, a_reason);'), 'every failed capture finishes its ticket');
// Overrides: only on copies built from records, through the copy's own shader property.
assert(rules.includes('"\\"overrides\\" apply to copies built from records (\\"base\\"), not to a live actor"'), 'no overrides on a live copy');
const overrides = creature.slice(creature.indexOf('int ApplyDiffuseOverrides('), creature.indexOf('    // An NPC skin override may belong'));
assert(overrides.includes('lighting->SetMaterial(replacement, false);') && overrides.includes('Feature::kFaceGen'), 'a new material on the copy, never FaceGen');

// The page: three calls on the module object, by handle, ended by leaving the tab, turnable.
for (const call of ['requestPreview:', 'showPreview:', 'capturePreview:']) assert(modules.includes(call), 'mod.' + call.slice(0, -1));
assert(page.includes("if (moduleActorPreview && moduleActorPreview.route.dataset.routePanel !== route) stopModuleActorPreview();"), 'leaving the tab ends it');
assert(/frame\.addEventListener\('pointermove', move\);[\s\S]*frame\.addEventListener\('wheel', wheel, \{ passive: false \}\);/.test(page), 'drag and wheel turn and zoom it');
assert(page.includes("(peopleSurfaceOwner === 'module' && moduleActorPreview && !moduleActorPreview.route.hidden && moduleActorPreview.frame.classList.contains('is-live'))"), 'the right stick turns it');
assert(/window\.dovahhubModulePreviewShow = function \(module, handle, elementId, head\) \{[\s\S]{0,200}\^\[A-Za-z0-9_-\]\{1,64\}\$/.test(page), 'native\'s ShowPreview finds the element by a checked id');
assert(style.includes('## 3D previews and stills') && style.includes('mod.capturePreview(handle'), 'MODULE-STYLE.md shows how');
console.log('PASS module previews wired: the header\'s 7 calls appended behind 0.97.7, the table, native\'s page calls, copies never freed, one capture at a time in the module\'s folder, overrides only on record copies, and the page\'s requestPreview, showPreview and capturePreview');
