const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');
const read = file => require('./lib/source.cjs').readSource(file);
const codes = ['en', 'fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko'];
const context = {window:{}}; for (const code of codes) vm.runInNewContext(read('web/translations/' + code + '.js'), context);
const catalog = context.window.DovahHubTranslations;
const parameters = text => (text.match(/\{\d+\}/g) || []).sort().join(',');
assert.equal(Object.keys(catalog.locales).length, 9);
for (const [code, entries] of Object.entries(catalog.locales)) {
  assert.equal(Object.keys(entries).length, Object.keys(catalog.source).length, code);
  for (const [key, text] of Object.entries(catalog.source)) {
    assert(entries[key] && !entries[key].includes('\ufffd'), code + ': ' + key);
    assert.equal(parameters(entries[key]), parameters(text), code + ': parameters ' + key);
  }
}
for (const code of codes) assert(!/[^\x00-\x7f]/.test(read('web/translations/' + code + '.js')), code + ': compiled catalog is safe ASCII JavaScript');
// DHUB-42: one script per language, built from locales/*.json, each string shipped once.
assert(!fs.existsSync('web/translations.js'), 'no all-languages catalogue');
assert.deepEqual(fs.readdirSync('web/translations').sort(), codes.map(code => code + '.js').sort());
for (const code of codes.slice(1)) {
  const one = {window:{DovahHubTranslations:{source:{}, locales:{}}}}; vm.runInNewContext(read('web/translations/' + code + '.js'), one);
  assert.deepEqual(Object.keys(one.window.DovahHubTranslations.locales), [code], code + '.js holds only its own language');
}
for (const file of fs.readdirSync('web').filter(n => /\.(js|html)$/.test(n))) {
  for (const match of read('web/' + file).matchAll(/(?:message\("|data-i18n(?:-[a-z-]+)?="|data-i18n=\\")(?<key>s_[a-f0-9]{12})/g)) assert(catalog.source[match.groups.key], file + ': ' + match.groups.key);
}
const main = read('src/main.cpp'), page = read('web/index.html'), pack = read('scripts/package.ps1');
for (const file of ['web/index.html', 'web/i18n.js', 'web/player-outfits.js', 'web/modules.js', 'web/web-bridge.js']) {
  for (const match of read(file).matchAll(/(?:DovahHubI18n\.)?(?:ui|phrase)\('([^'\n]+)'/g)) assert(Object.values(catalog.source).includes(match[1]), file + ': missing phrase ' + match[1]);
}
assert(page.includes('<code>Data/SKSE/Plugins/DovahHub.ini</code>'), 'file paths remain literal');
for (const contract of ['IsKnownLanguage(language)', '<< "Language="', '{ "dovahhubSetLanguage", OnWebSetLanguage }']) assert(main.includes(contract), contract);
for (const asset of ['i18n.js','i18n.css']) assert(page.includes(asset) && pack.includes(asset), asset);
// The page loads English up front and only the chosen language after it.
assert(page.indexOf('<script src="translations/en.js"></script>') < page.indexOf('src="i18n.js"'));
assert.equal((page.match(/translations\/[a-zA-Z-]+\.js/g) || []).length, 1, 'index.html names no other language');
const runtime = read('web/i18n.js');
assert(runtime.includes("const scriptFor = code => 'translations/' + code + '.js';") && runtime.includes('loadLanguage(wanted)'));
// DHUB-214: the list of mod menus ships its own catalogues (web\menu\locales), which its page reads as they are
// DHUB-215: and the Herald page's own catalogue, locales.js, is a script the page loads (DovahHeraldry's page as it was)
assert(pack.includes("'..\\web\\translations\\*.js'") && !/(?<!menu\\)locales(?!\.js')/.test(pack.split('\n').filter(line => !line.trim().startsWith('#')).join('\n')), 'packaged once, sources not shipped');
assert(page.indexOf('src="i18n.js"') < page.indexOf('src="controller.js"'));
assert(read('web/modules.js').includes("script.textContent = String(file.text || '') + '\\n//# sourceURL="), 'module scripts remain executable source, outside translation');
assert(!page.includes('DovahHubI18n.textNode(alchemy ? cell('), 'crafting table cells stay DOM nodes');
assert(!page.includes('DovahHubI18n.textNode(containerSide'), 'container prompts stay clickable nodes');
console.log('PASS languages: complete catalogs, parameter parity, encoding, message references, persistent native setting and packaged assets');
