// DHUB-205: DovahHub declares exactly Skyrim SE/AE 1.6.1170 to SKSE, with no version-independence bits and no claim
// that it uses no structs, and SKSEPlugin_Load checks the game version before SKSE::Init (which loads the address
// library and ends the game with a message box when there is none). tests/runtime-gate.cpp covers the rule itself.
const assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const compat = read('src/RuntimeCompatibility.h'), main = read('src/main.cpp'), gate = read('src/RuntimeGate.h');
const readme = read('README.md'), build = read('xmake.lua');

assert(compat.includes('version.CompatibleVersions({ SKSE::RUNTIME_SSE_1_6_1170 });'), 'exactly 1.6.1170');
for (const call of ['UsesAddressLibrary', 'UsesSigScanning', 'UsesUpdatedStructs', 'UsesNoStructs'])
  assert(!compat.includes('version.' + call + '('), 'no ' + call + '()');
assert(/return a_major == 1 && a_minor == 6 && a_patch == 1170;/.test(gate), 'the gate: 1.6.1170 only');

const load = main.slice(main.indexOf('SKSEPlugin_Load(const SKSE::LoadInterface* a_skse)'));
const at = (text) => { const i = load.indexOf(text); assert(i >= 0, text); return i; };
assert(at('!DovahHub::RuntimeGate::Supported(game.major(), game.minor(), game.patch())') < at('SKSE::Init(a_skse);'), 'the version is checked before SKSE::Init');
assert(at('const auto game = a_skse->RuntimeVersion();') < at('SKSE::Init(a_skse);'), 'from SKSE\'s runtime version, which needs no address library');
assert(/DovahHub::RuntimeGate::UnsupportedLine\(game\.major\(\), game\.minor\(\), game\.patch\(\), game\.build\(\)\) << '\\n';\s*\}\s*return false;/.test(load), 'one line in DovahHub.log, then no load');
assert(!/REL::(Relocation|ID|RelocationID|Offset)\b/.test(load.slice(0, at('SKSE::Init(a_skse);'))), 'no game address before the check');

assert(/^- Skyrim Special Edition \/ Anniversary Edition 1\.6\.1170 only\. 1\.7\.104 and other versions aren't supported/m.test(readme), 'the README says 1.6.1170 only');
assert(build.includes("{ 'runtime-gate' },"), 'the native test is built and run');
console.log('PASS runtime version: SKSE told exactly 1.6.1170, no independence bits, the game version checked before SKSE::Init');
