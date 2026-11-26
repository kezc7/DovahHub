// DHUB-194: every overlay is on DovahHubOverlays' stack, so Escape and a DovahHub close reach the right one, and none
// keeps an Escape listener of its own that could act out of turn. DovahHubChoices' API for add-on pages is unchanged.
const assert = require('node:assert');
const fs = require('node:fs');
const read = file => fs.readFileSync(file, 'utf8').replace(/\r\n/g, '\n');

const controller = read('web/controller.js');
const stackAt = controller.indexOf('global.DovahHubOverlays = {');
assert(stackAt > 0 && stackAt < controller.indexOf('if (global.MeridianInput) return;'), 'the stack is there whichever host provides the pad');
assert(/if \(item\.escape === 'own'\) return;\s*event\.preventDefault\(\);\s*event\.stopImmediatePropagation\(\);\s*if \(item\.escape === 'block'\) return;/.test(controller), 'Escape: the top overlay\'s alone');

const page = require('./lib/source.cjs').readPage().replace(/\r\n/g, '\n');  // DHUB-195: index.html and the tabs moved out of it
for (const [name, root] of [['soul gem picker', 'chargePicker'], ['wheel editor', 'wheelEditor'], ['rank order', 'rankOrderDialog'], ['game question', 'gameQuestion'], ['mod dialog', 'modDialog']]) {
  assert(page.includes(`window.DovahHubOverlays.register({ name: '${name}', root: ${root}`), name + ' is an overlay');
}
for (const open of ['chargeOpen()', 'wheelOpen()', 'rankOrderOpen()', 'gameQuestion.hidden']) {
  assert(!page.includes(`if (!${open} || event.key !== 'Escape') return;`) && !page.includes(`if (${open} || event.key !== 'Escape') return;`), open + ' has no Escape listener of its own');
}
assert(!/modDialogOpen\(\)\) return;[\s\S]{0,700}if \(event\.key === 'Escape'\)/.test(page), 'the mod dialog has no Escape listener of its own');
// API review L12: the pad is paused first, then the overlays close before any other reset, each step on its own.
assert(/window\.dovahhubClosed = function \(\) \{\s*const step = window\.dovahhubStep;(\s*\/\/[^\n]*\n)*\s*step\('pause input'[^\n]*\n(\s*\/\/[^\n]*\n)*\s*step\('overlays', function \(\) \{ if \(window\.DovahHubOverlays\) window\.DovahHubOverlays\.closeAll\('hub'\); \}\);/.test(page), 'a DovahHub close closes the overlays first');

const card = read('web/card.js');
assert(card.includes("window.DovahHubOverlays.register({ name: 'card', root: modal"), 'the card is an overlay');
assert(!/event\.key !== 'Escape'/.test(card), 'the card has no Escape listener of its own');
const modules = read('web/modules.js');
assert(modules.includes("window.DovahHubOverlays.push({ name: 'module confirm', close: function () { done(false); }, closeOnHubClose: true })"), 'a module\'s confirm box is an overlay');
assert(modules.includes("window.DovahHubOverlays.push({ name: 'key capture', escape: 'own'"), 'a key capture is an overlay with its own keys');
assert(/if \(padStop\) padStop\(\);\s*popOverlay\(\);/.test(modules), 'a key capture leaves the stack when it ends');
const dropdowns = read('web/dropdowns.js');
assert(dropdowns.includes("list.pop = window.DovahHubOverlays.push({ name: 'dropdown', escape: 'own', close: function () { close(false); }, closeOnHubClose: true });"), 'a list is an overlay with its own keys');
assert(/list = null;\s*if \(current\.pop\) current\.pop\(\);/.test(dropdowns), 'a list leaves the stack when it closes');

// DovahHubChoices: the same object add-on pages feature-detect and call.
const api = dropdowns.match(/window\.DovahHubChoices = Object\.freeze\(\{([\s\S]*?)\n  \}\);/)[1];
const keys = [...api.matchAll(/^\s{4}(\w+):/gm)].map(m => m[1]);
assert.deepStrictEqual(keys, ['version', 'create', 'upgrade', 'open', 'close', 'isOpen', 'openSelect', 'button'], 'DovahHubChoices keeps its API: ' + keys.join());
assert(/version: 3,/.test(api), 'DovahHubChoices is still version 3');
assert(dropdowns.includes('window.dovahhubCloseDropdown = function () { close(false); };'), 'dovahhubCloseDropdown stays');
assert(modules.includes('window.dovahhubCancelKeyCaptures = function ()') && modules.includes('window.dovahhubCancelModuleConfirm = function ()'), 'the cancel hooks stay');

console.log('PASS overlays: every overlay on one stack, no Escape listener of its own, DovahHubChoices unchanged');
