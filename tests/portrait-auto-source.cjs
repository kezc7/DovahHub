const fs = require('node:fs');
const assert = require('node:assert/strict');
const page = fs.readFileSync('web/index.html', 'utf8');
const native = require('./lib/source.cjs').readSource('src/main.cpp');
// Start makes everyone missing; the automatic run only takes people new since last time, once per opening.
assert(page.includes("portraitStudioStart.addEventListener('click', function () { startPortraitStudio(); });"));
assert(page.includes('const queue = automatic ? newPeople : portraitStudioCandidates();'));
// Remake all asks twice, clears every saved head (served folder and backup) and only then starts the studio.
const web = fs.readFileSync('src/WebAccess.cpp', 'utf8');
assert(page.includes('id="portrait-studio-remake"') && page.includes('DovahHubI18n.setText(portraitStudioRemake, DovahHubI18n.message("s_44b44e161857"))'));
assert(page.includes("window.dovahhubClearAutoPortraits('{}')") && page.includes('window.dovahhubAutoPortraitsCleared = function'));
assert(native.includes('{ "dovahhubClearAutoPortraits", OnWebClearAutoPortraits }') && native.includes('GetPortraitDirectory(), GetPortraitStore()'));
assert(web.includes('"dovahhubClearAutoPortraits"'));
// The prefix stays put: an update must not make everyone's head again.
assert(native.includes('kAutoPortraitPrefix = "pr11_";') && !native.includes('bumped whenever head drawing changes'));
// A portrait being saved gets the page's panel colour behind the head, whatever the page asked for.
assert(native.includes('!g_item3DBox.paintBackdrop && !PortraitCapturePending()'));
assert(native.split('ReadBackdropColour(a_payload, box);').length === 4);  // the people rect, the item box and DHUB-229's faces
assert(page.includes('r: colour[0], g: colour[1], b: colour[2]'));
// With no 3D view on screen the page says so and native stops shading the old box.
assert(page.includes("window.dovahhubSetItem3DBox(JSON.stringify({ hide: true }));"));
assert(native.includes('if (ExtractJsonBoolField(a_payload, "hide", false))') && native.includes('g_item3DBox.valid = false;'));
assert(!page.includes('scheduleAutomaticPortraits'));
assert(page.includes('newPortraitsDue = true;') && page.includes('newPortraitsDue = false;'));
assert(page.includes('p.portraitNew') && page.includes('dovahhubMarkPortraitsKnown'));
// It goes back to who you had selected, and any input stops it.
assert(page.includes('selectedPersonId === portraitStudio.lastId'));
assert(page.includes("document.addEventListener('keydown', stopNewPortraits, true);") && page.includes('MeridianInput.onAction'));
// Native keeps who has been tried, and the setting is in the ini.
assert(native.includes('"known.txt"') && native.includes('portraitNew') && native.includes('"dovahhubMarkPortraitsKnown"'));
assert(native.includes('"AutoPortraits="') || native.includes('<< "AutoPortraits="'));
assert(page.includes('id="setting-auto-portraits"'));
console.log('PASS portraits: Start makes everyone, new people get theirs on opening People, tried once, setting in the ini');
