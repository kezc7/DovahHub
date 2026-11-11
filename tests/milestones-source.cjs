// Milestones: wiring checks on the real sources.
const fs=require('node:fs'),assert=require('node:assert/strict');
const page=fs.readFileSync('web/milestones.js','utf8'),html=fs.readFileSync('web/index.html','utf8'),pack=fs.readFileSync('scripts/package.ps1','utf8');
// Chains onto the Stats reply instead of replacing it; no storage, no writes, no HTML injection.
assert(page.includes('const previous = window.dovahhubSetStats')&&page.includes('previous(payload)'));
assert(!/innerHTML|insertAdjacentHTML|localStorage|window\.dovahhub(?!SetStats|GetStats|Milestones)[A-Za-z]+\(/.test(page));
// One table, in the DLL (checked by tests/milestone-table.cpp); the page only validates it.
assert(!page.includes('const MILESTONES = [')&&page.includes('MILESTONES = readTable(payload && payload.milestones)'));
assert(require('./lib/source.cjs').readSource('src/main.cpp').includes('{ "milestones", std::move(milestones) }'));
assert(html.includes('data-route="milestones"')&&html.includes('data-route-panel="milestones"')&&html.includes('<script src="milestones.js"></script>'));
assert(html.indexOf('window.dovahhubSetStats = function')<html.indexOf('<script src="milestones.js"></script>'));
assert(pack.includes('milestones.js')&&pack.includes('milestones.css'));
console.log('PASS milestones source: chains the Stats reply, read-only, table from the DLL, wiring, packaged');
