// DHUB-66: a person whose preview copies are used up still gets a preview (the head), and Companions shows
// a follower's full reference ID, not an ESL record's local part.
const fs = require('node:fs'), assert = require('node:assert/strict');
const main = require('./lib/source.cjs').readSource('src/main.cpp'), page = fs.readFileSync('web/index.html', 'utf8');
const body = main.slice(main.indexOf('    bool LoadPersonBody('), main.indexOf('    // Keep the copied skeleton'));
assert(/else if \(g_previewCopies\.Full\(a_formId\)\) \{[\s\S]{0,300}showing the head"[\s\S]{0,120}return false;/.test(body), 'at the cap: no copy, and the caller is told');
assert(!/g_previewCopies\.Full\(a_formId\)\) \{[\s\S]{0,300}PersonStatus::Failed/.test(body), 'no failed preview at the cap');
assert.equal((body.match(/return false;/g) || []).length, 1, 'only the cap hands over to the head');
assert(/if \(!\(fullBody && g_liveBodyPreviews\.load\(\) && LoadPersonBody\(formId\)\)\) \{\s*LoadPersonHead\(formId\);/.test(main), 'the caller shows the head');
assert(page.includes("const shownFormId = companion.refId > 0 ? (companion.refId >>> 0).toString(16).toUpperCase().padStart(8, '0') : companion.formId;"), 'the reference ID shown');
console.log('PASS preview cap: a person at the copy cap gets the head; Companions shows the full reference ID');
