// DHUB-214: src/host/magelight/MagelightUI_API.h is Magelight UI 1.11.0's header as published (its SOURCE note), so the
// built-in list and DovahHub's PageUp entry are built against the API they call.
const assert = require('assert');
const crypto = require('crypto');
const fs = require('fs');

const header = fs.readFileSync('src/host/magelight/MagelightUI_API.h', 'utf8').replace(/\r\n/g, '\n');
const sha = crypto.createHash('sha256').update(header, 'utf8').digest('hex');
assert.equal(sha, 'b7668dd81c2bab3ef0cfdf278cdc15d66e2ef595524c1e3a096d6b74e57c77c8', 'MagelightUI_API.h is v1.11.0 as published');
const source = fs.readFileSync('src/host/magelight/SOURCE', 'utf8');
assert(source.includes('v1.11.0') && source.includes(sha), 'SOURCE names the release and its SHA-256');
assert(header.includes('SetViewLauncherEntry'), '1.11 has the launcher entry');

// Q11: one entry for DovahHub in Magelight's mod list, gated on 1.11
const view = fs.readFileSync('src/host/MagelightView.cpp', 'utf8');
assert(/hostVersionNumber >= ML::PackVersion\(1, 11, 0\)[\s\S]{0,400}SetViewLauncherEntry/.test(view), 'the entry is set on 1.11 and later only');
assert.equal((view.match(/SetViewLauncherEntry\(/g) || []).length, 1, 'one entry, for DovahHub\'s own page');
// DMN-68: listed views of other mods are skipped with a reason: 1.11 has no call that opens another mod's listed view
assert(!header.includes('OpenModView') && !header.includes('EnumerateMods'), '1.11 still has no way to open another mod\'s view');
console.log('PASS Magelight 1.11.0 header as published; DovahHub has one PageUp entry');
