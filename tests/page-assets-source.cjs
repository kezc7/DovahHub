// Every local script, stylesheet, manifest and icon the page loads is copied by scripts/package.ps1, so nothing new on
// the page is left out of the zip (0.99.0 added several files at once).
const fs = require('node:fs'), assert = require('node:assert/strict');
const page = fs.readFileSync('web/index.html', 'utf8'), pack = fs.readFileSync('scripts/package.ps1', 'utf8').replace(/\r\n/g, '\n');
const refs = new Set();
for (const m of page.matchAll(/<(?:script|link)\b[^>]*\b(?:src|href)="([^":?#]+)"/g)) {
  const ref = m[1];
  if (/^(?:#|data:|https?:)/.test(ref) || ref.startsWith('translations/')) continue;
  refs.add(ref);
}
const named = new Set([...pack.matchAll(/'\.\.\\web\\([^']+)'/g)].map(m => m[1].replace(/\\/g, '/')));
for (const m of pack.matchAll(/foreach \(\$asset in @\(([^)]*)\)\)/g)) for (const q of m[1].matchAll(/'([^']+)'/g)) named.add(q[1]);
const globbed = (ref) => (ref.startsWith('art/') && (/\.svg$/.test(ref) || /^art\/app-icon-[^/]+\.png$/.test(ref))) || ref.startsWith('fonts/') || ref.startsWith('theme/fonts/');
let checked = 0;
for (const ref of refs) {
  assert(fs.existsSync('web/' + ref), ref + ' is in web/');
  assert(named.has(ref) || globbed(ref), ref + ' is copied by scripts/package.ps1');
  ++checked;
}
// The manifest's icons too.
for (const icon of JSON.parse(fs.readFileSync('web/manifest.webmanifest', 'utf8')).icons) {
  assert(fs.existsSync('web/' + icon.src) && globbed(icon.src), icon.src + ' is shipped');
  ++checked;
}
console.log('PASS page assets: ' + checked + ' files the page loads are all copied into the zip');
