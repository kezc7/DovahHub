// DHUB-236, DHUB-237 and DHUB-238: a module tab's prompt bar and capture mode are in the page, wired into the prompt bar and
// the controller handler, and written down where module authors read (the API header and MODULE-STYLE.md), with the
// note that names are made for a pad player while DovahHub has no on-screen keyboard.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const modules = fs.readFileSync('web/modules.js', 'utf8');
const page = fs.readFileSync('web/index.html', 'utf8');
const header = fs.readFileSync('src/api/DovahHub_API.h', 'utf8');
const style = fs.readFileSync('src/api/MODULE-STYLE.md', 'utf8');
assert(/setPrompts: function \(list\) \{ setModulePrompts\(entry, list\); \}/.test(modules), 'mod.setPrompts');
assert(/capture: function \(options\) \{ return startModuleCapture\(entry, options\); \}/.test(modules), 'mod.capture');
assert(/const HUB_CONTROLS = \['leftShoulder', 'rightShoulder'\]/.test(modules), 'LB and RB stay DovahHub\'s');
assert(/const CAPTURE_HOLD_MS = 2000;/.test(modules), 'B held for two seconds ends a capture');
assert(/closeOnTabSwitch: true/.test(modules.slice(modules.indexOf('function startModuleCapture'))), 'a tab change ends a capture');
assert(page.includes('window.dovahhubModulePrompts(activeRoute(), !!gamepad, controlLabel)'), 'renderPrompts asks the module first');
const handler = page.slice(page.indexOf('function handleControllerAction'));
assert(handler.indexOf('window.dovahhubModulePadAction(event)') > 0 && handler.indexOf('window.dovahhubModulePadAction(event)') < handler.indexOf('stepRoute('), 'a module prompt takes its button before DovahHub does');
assert(/kHostWithModuleInput = 9944;/.test(header) && /mod\.setPrompts/.test(header) && /mod\.capture/.test(header), 'the header names both, from 0.99.44');
assert(style.includes('## Your own prompt bar') && style.includes('## Reading a button or key (capture mode)'), 'MODULE-STYLE.md explains both');
assert(/## Names without a keyboard[\s\S]*make the name for them/.test(style), 'DHUB-238: names are made for a pad player');
console.log('PASS module input: setPrompts and capture in the page, the prompt bar and the controller handler, in the header and MODULE-STYLE.md; names made for pad players');
