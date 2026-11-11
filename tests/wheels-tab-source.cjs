// Wheels tab: DovahWheel's whole model in one read, the edits it allows, managed wheels left alone,
// and the tab under Integrations only while a wheel host answers.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const page = fs.readFileSync('web/index.html', 'utf8');
const tab = fs.readFileSync('web/wheels.js', 'utf8');
const pack = fs.readFileSync('scripts/package.ps1', 'utf8');
const api = fs.readFileSync('src/api/DovahWheel_API.h', 'utf8');

assert(api.includes('Served by\n// DovahWheel 0.1.5 and later') || api.includes('Served by\r\n// DovahWheel 0.1.5 and later'));
const state = main.slice(main.indexOf('    void SendWheelState('), main.indexOf('    void OnWebWheelGet('));
assert(state.includes('dovahWheel->GetModelJson()') && state.includes('state["host"]') && state.includes('entry["action"]'));
const editFn = main.slice(main.indexOf('    void OnWebWheelEdit('), main.indexOf('    void OnDataLoaded()'));
for (const op of ['"addSlot"', '"clear"', '"rename"', '"layout"', '"action"', '"try"']) assert(editFn.includes('op == ' + op), op);
assert(editFn.includes('dovahWheel->SetWheelText(wheel, text.c_str(), nullptr)') && editFn.includes('dovahWheel->SetEntryAction(wheel, entry, action.c_str())'));
// Managed wheels are refused before any edit; trying the wheel closes DovahHub first.
assert(editFn.indexOf('api->IsManagedWheel(wheel)') < editFn.indexOf('op == "addSlot"'));
assert(editFn.indexOf('CloseView();') < editFn.indexOf('wheelApi->Open()'));

assert(page.includes('data-group="integrations" class="hearth-route-tab" data-route="wheels"') && page.includes('id="wheels-tab" hidden'));
assert(page.includes('<script src="wheels.js"></script>') && page.includes('<link rel="stylesheet" href="wheels.css">'));
assert(page.includes("if (route === 'wheels' && window.dovahhubWheelsEnter) window.dovahhubWheelsEnter();"));
assert(page.includes('if (window.dovahhubWheelsTab) window.dovahhubWheelsTab(state);'));
assert(tab.includes('tab.hidden = !(next && next.available);'));
assert(tab.includes('const editable = !wheel.managed && !state.busy && !pending;'));
assert(pack.includes("web\\wheels.js") && pack.includes("web\\wheels.css"));
// DovahWheel 0.1.6's full action list when the model carries it, else the actions already on a wheel.
assert(api.includes('kHostWithActionsJson = 106') && state.includes('DOVAHWHEEL_API::ActionsJson(dovahWheel)') && state.includes('if (offered.is_array())'));
console.log('PASS wheels tab: one model read, action list, edits, managed wheels read-only, tab only with a wheel host');
