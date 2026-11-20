// DHUB-136 (TEAM-RULES): the release runs every test file in the repository; a test no build runs doesn't count.
// - every native test (tests/*.cpp) is a target the build compiles and runs (xmake.lua runs each after building it);
// - release.ps1 runs every source test (tests/*.cjs) and every browser check (tests/*-browser-check.js) and stops on
//   the first failure;
// - every browser check can run: in the page (module.exports) or as "async page => { ... }" through
//   tests/lib/cdp-page.cjs, with the setup files its "// setup:" line names present;
// - no other kind of test file sits in tests/ unrun.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const xmake = fs.readFileSync('xmake.lua', 'utf8');
const release = fs.readFileSync('scripts/release.ps1', 'utf8');
const files = fs.readdirSync('tests').filter(name => fs.statSync(path.join('tests', name)).isFile());

const native = files.filter(name => name.endsWith('.cpp'));
assert(native.length > 0);
for (const name of native) {
  const base = name.slice(0, -4);
  assert(xmake.includes("'tests/" + name + "'") || new RegExp("\\{ '" + base + "'").test(xmake), name + ' is built and run by xmake.lua');
}
assert(/after_build\(function\(target\)\s*os\.execv\(target:targetfile\(\), arguments/.test(xmake), 'each native test runs after it is built');

const build = release.indexOf('xmake build -P $buildRoot -y -j 6');
const sourceLoop = release.indexOf("Get-ChildItem -LiteralPath (Join-Path $root 'tests') -Filter '*.cjs' -File");
const browserLoop = release.indexOf("Get-ChildItem -LiteralPath (Join-Path $root 'tests') -Filter '*-browser-check.js' -File");
const zipped = release.indexOf('Write-ReleaseZip $stage $zip');
assert(build > 0 && sourceLoop > build && browserLoop > sourceLoop && browserLoop < zipped, 'source tests, then browser checks, after the build and before anything is zipped');
assert(/throw "source test \$\(\$test\.Name\) failed/.test(release) && /throw "browser check \$\(\$check\.Name\) failed/.test(release), 'the first failure stops the release, named');
assert(release.includes("@('tests/module-host-browser-check.js')"), 'module-host-browser-check.js runs as a check of its own too');

const { isSnippet, readSnippet } = require('./lib/cdp-page.cjs');
const checks = files.filter(name => name.endsWith('-browser-check.js'));
const setups = files.filter(name => name.endsWith('-browser-setup.js'));
for (const name of checks) {
  const file = path.join('tests', name);
  if (name === 'module-host-browser-check.js') continue;
  const text = fs.readFileSync(file, 'utf8');
  if (/module\.exports\s*=/.test(text)) continue;
  assert(isSnippet(file), name + ' is module.exports or async page => { ... }');
  const snippet = readSnippet(path.resolve(file));
  assert.equal(typeof snippet.fn, 'function', name + ' reads as a function');
  for (const setup of snippet.setups) assert(fs.existsSync(setup), name + ': its setup ' + path.basename(setup) + ' is there');
}
for (const name of setups) {
  assert(checks.some(check => fs.readFileSync(path.join('tests', check), 'utf8').includes('// setup: ') && fs.readFileSync(path.join('tests', check), 'utf8').match(/^\/\/ setup: .*$/m)[0].includes(name)),
    name + ' is named by a check (a setup file no check uses would never run)');
}

const counted = file => file.endsWith('.cpp') || file.endsWith('.cjs') || file.endsWith('-browser-check.js') || file.endsWith('-browser-setup.js');
const other = files.filter(name => !counted(name) && /\.(js|cjs|mjs|py|ps1|cpp|h)$/.test(name));
assert.deepEqual(other, [], 'no other test file in tests/ that no build runs: ' + other.join(', '));
console.log('PASS release runs every test: ' + native.length + ' native, ' + files.filter(n => n.endsWith('.cjs')).length + ' source and ' + checks.length +
  ' browser checks, each run by the release build; ' + setups.length + ' setup files, each named by a check');
