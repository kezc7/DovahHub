// DHUB-205, DHUB-283: DovahHub declares exactly Skyrim SE/AE 1.6.1170 and 1.7.104 to SKSE, each by name, with no
// version-independence bits and no claim that it uses no structs, and SKSEPlugin_Load checks the game version before
// SKSE::Init (which loads the address library and ends the game with a message box when there is none).
// tests/runtime-gate.cpp covers the rule itself; tools/skse-versions.py reads the same declaration out of the built DLL.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const compat = read('src/RuntimeCompatibility.h'), main = read('src/main.cpp'), gate = read('src/RuntimeGate.h');
const readme = read('README.md'), build = read('xmake.lua');

assert(compat.includes('version.CompatibleVersions({ SKSE::RUNTIME_SSE_1_6_1170, RUNTIME_SSE_1_7_104 });'), 'exactly 1.6.1170 and 1.7.104');
assert(compat.includes('inline constexpr REL::Version RUNTIME_SSE_1_7_104{ 1, 7, 104, 0 };'), '1.7.104 by its four numbers');
assert(compat.includes('static_assert(RUNTIME_SSE_1_7_104.pack() == 0x01070680);'), 'packed as SKSE 2.3.1\'s RUNTIME_VERSION_1_7_104');
assert.equal((compat.match(/CompatibleVersions\(/g) || []).length, 1, 'one list');
assert(!/RUNTIME_SSE_LATEST|RUNTIME_LATEST|RUNTIME_SSE_1_7_99|VersionIndependence|RuntimeCompatibility\(/.test(compat.replace(/\/\/[^\n]*/g, '')), 'no "latest", no 1.7.99, no independence');
for (const call of ['UsesAddressLibrary', 'UsesSigScanning', 'UsesUpdatedStructs', 'UsesNoStructs'])
  assert(!compat.includes('version.' + call + '('), 'no ' + call + '()');
assert(gate.includes('return a_major == 1 && ((a_minor == 6 && a_patch == 1170) || (a_minor == 7 && a_patch == 104));'), 'the gate: 1.6.1170 and 1.7.104');

const load = main.slice(main.indexOf('SKSEPlugin_Load(const SKSE::LoadInterface* a_skse)'));
const at = (text) => { const i = load.indexOf(text); assert(i >= 0, text); return i; };
assert(at('!DovahHub::RuntimeGate::Supported(game.major(), game.minor(), game.patch())') < at('SKSE::Init(a_skse);'), 'the version is checked before SKSE::Init');
assert(at('const auto game = a_skse->RuntimeVersion();') < at('SKSE::Init(a_skse);'), 'from SKSE\'s runtime version, which needs no address library');
assert(/DovahHub::RuntimeGate::UnsupportedLine\(game\.major\(\), game\.minor\(\), game\.patch\(\), game\.build\(\)\) << '\\n';\s*\}\s*return false;/.test(load), 'one line in DovahHub.log, then no load');
assert(!/REL::(Relocation|ID|RelocationID|Offset)\b/.test(load.slice(0, at('SKSE::Init(a_skse);'))), 'no game address before the check');

assert(/^- Skyrim Special Edition \/ Anniversary Edition 1\.6\.1170 and Steam's 1\.7\.104 only\. Other versions aren't supported/m.test(readme), 'the README says 1.6.1170 and 1.7.104');
assert(readme.includes('Built for Skyrim AE 1.6.1170 and 1.7.104.'), 'and in its opening lines');
assert(build.includes("{ 'runtime-gate' },"), 'the native test is built and run');
console.log('PASS runtime version: SKSE told exactly 1.6.1170 and 1.7.104, no independence bits, the game version checked before SKSE::Init');
