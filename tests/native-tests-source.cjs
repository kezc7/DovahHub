// DHUB-78: every native test runs with the build. Each tests/*.cpp is in a target in xmake.lua, every test target runs
// its program after it's built (so the release build fails on a failed check), none is switched off by default, and
// no test uses plain assert (a release build compiles it out unless the file undoes NDEBUG first).
const fs = require('node:fs'), path = require('node:path'), assert = require('node:assert/strict');
const xmake = fs.readFileSync('xmake.lua', 'utf8').replace(/\r\n/g, '\n');
const files = fs.readdirSync('tests').filter(f => f.endsWith('.cpp')).map(f => f.replace(/\.cpp$/, '')).sort();

// The table the loop builds (one entry per test file) and the targets written out by hand.
const table = xmake.slice(xmake.indexOf('local native_tests = {'), xmake.indexOf('for _, t in ipairs(native_tests) do'));
assert(table.length > 200, 'the native_tests table');
const inTable = new Set([...table.matchAll(/^ {4}\{ '([a-z0-9-]+)'/gm)].map(m => m[1]));
const byHand = new Set([...xmake.matchAll(/add_files\('tests\/([a-z0-9-]+)\.cpp'/g)].map(m => m[1]));
const missing = files.filter(f => !inTable.has(f) && !byHand.has(f));
assert.deepEqual(missing, [], 'every tests/*.cpp has a target');
for (const f of inTable) assert(files.includes(f), f + ' is in the table but tests/' + f + '.cpp is gone');

// Every test target runs after it's built, and none is off by default.
const targets = xmake.split(/\ntarget\(/).slice(1).map(t => ({ name: t.slice(1, t.indexOf("'", 1)), body: t }));
const tests = targets.filter(t => /^dhub-/.test(t.name));
assert(tests.length >= 10, 'the hand-written test targets');
for (const t of tests) {
  assert(/after_build\(function\(target\)\s*os\.execv\(target:targetfile\(\)/.test(t.body), t.name + ' runs its program after the build');
  assert(!/set_default\(false\)/.test(t.body), t.name + ' is built by default');
}
const loop = xmake.slice(xmake.indexOf('for _, t in ipairs(native_tests) do'));
assert(/after_build\(function\(target\)\s*os\.execv\(target:targetfile\(\)/.test(loop), 'the table\'s targets run after the build');

// Checks that always run.
for (const f of files) {
  const s = fs.readFileSync(path.join('tests', f + '.cpp'), 'utf8');
  assert(!/(^|[^\w])assert\(/m.test(s.replace(/static_assert\(/g, '')), f + '.cpp uses plain assert');
}
console.log('PASS native tests: all ' + files.length + ' tests/*.cpp have a target that runs after every build; no plain assert');
