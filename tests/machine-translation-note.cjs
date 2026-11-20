// The suite's decision (5 Nov): machine translations ship, labelled under the Language setting in
// every language, with a line in the README.
const fs = require('node:fs');
const vm = require('node:vm');
const assert = require('node:assert/strict');
const english = 'Translations other than English are machine translations; corrections welcome.';
const key = 's_' + require('node:crypto').createHash('sha1').update(english).digest('hex').slice(0, 12);
const page = fs.readFileSync('web/index.html', 'utf8');
const row = page.slice(page.indexOf('<span data-i18n="s_9407e9ca65ce">Interface language</span>'), page.indexOf('id="setting-language"'));
assert(row.includes(`<span data-i18n="${key}">${english}</span>`), 'the note sits under the Language setting');
const context = { window: {} };
for (const code of ['en', 'fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko']) vm.runInNewContext(fs.readFileSync('web/translations/' + code + '.js', 'utf8'), context);
const catalog = context.window.DovahHubTranslations;
assert.equal(catalog.source[key], english);
for (const [code, entries] of Object.entries(catalog.locales)) assert(entries[key] && entries[key] !== english, code + ' has its own note');
assert(/the other languages are machine\s+translations/.test(fs.readFileSync('README.md', 'utf8')), 'the README says so, in the author\'s voice');
console.log('PASS machine-translation note: under Language in all ten catalogues, and in the README');
