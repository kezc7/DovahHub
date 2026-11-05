// Compile reviewed locale sources into the page's local, fetch-free catalog.
const fs = require('fs');
const path = require('path');
const root = path.join(__dirname, '..', 'web');
const codes = ['en', 'fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko'];
const read = code => JSON.parse(fs.readFileSync(path.join(root, 'locales', code + '.json'), 'utf8'));
const source = read('en'), locales = {};
const parameters = value => (value.match(/\{\d+\}/g) || []).sort().join(',');
for (const code of codes.slice(1)) {
  const entries = read(code);
  for (const [key, value] of Object.entries(source)) {
    if (!entries[key] || parameters(value) !== parameters(entries[key])) throw Error(code + ': incomplete message ' + key);
  }
  locales[code] = Object.fromEntries(Object.keys(source).map(key => [key, entries[key]]));
}
const json = JSON.stringify({source, locales}).replace(/[\u007f-\uffff]/g, c => '\\u' + c.charCodeAt(0).toString(16).padStart(4, '0'));
fs.writeFileSync(path.join(root, 'translations.js'), 'window.DovahHubTranslations = ' + json + ';\n');
console.log(codes.length + ' languages, ' + Object.keys(source).length + ' messages each');
