// Compile reviewed locale sources (web/locales/*.json, never shipped) into the page's local,
// fetch-free catalogue: one script per language in web/translations/. The page always loads
// en.js (the English source, which every other language falls back to) and then only the
// chosen language's script (i18n.js).
const fs = require('fs');
const path = require('path');
const root = path.join(__dirname, '..', 'web');
const out = path.join(root, 'translations');
const codes = ['en', 'fr', 'de', 'it', 'es', 'pl', 'tr', 'zh-CN', 'ja', 'ko'];
const read = code => JSON.parse(fs.readFileSync(path.join(root, 'locales', code + '.json'), 'utf8'));
const ascii = value => JSON.stringify(value).replace(/[\u007f-￿]/g, c => '\\u' + c.charCodeAt(0).toString(16).padStart(4, '0'));
const source = read('en');
const parameters = value => (value.match(/\{\d+\}/g) || []).sort().join(',');
fs.mkdirSync(out, { recursive: true });
fs.writeFileSync(path.join(out, 'en.js'), 'window.DovahHubTranslations = ' + ascii({ source, locales: {} }) + ';\n');
for (const code of codes.slice(1)) {
  const entries = read(code);
  for (const [key, value] of Object.entries(source)) {
    if (!entries[key] || parameters(value) !== parameters(entries[key])) throw Error(code + ': incomplete message ' + key);
  }
  const locale = Object.fromEntries(Object.keys(source).map(key => [key, entries[key]]));
  fs.writeFileSync(path.join(out, code + '.js'), 'window.DovahHubTranslations.locales[' + JSON.stringify(code) + '] = ' + ascii(locale) + ';\n');
}
const legacy = path.join(root, 'translations.js');
if (fs.existsSync(legacy)) fs.unlinkSync(legacy);
console.log(codes.length + ' languages, ' + Object.keys(source).length + ' messages each');
