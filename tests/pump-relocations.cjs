// The game-thread pump's relocations (api/DovahGameThread.h) are in the 1.6.1170 address library the playtest game
// loads, so the hook can't meet a missing ID (DST-38 stopped the game on one). The library is read and decoded
// here the way CommonLib does it (format 2). DOVAH_ADDRESS_LIBRARY names another file.
// When crash logs from that game are on this machine, they also show the call: a return address at the main
// loop's ID +0x165 is the instruction after a 5-byte call at +0x160.
const fs = require('node:fs'), path = require('node:path'), os = require('node:os'), assert = require('node:assert/strict');
const header = fs.readFileSync('src/api/DovahGameThread.h', 'utf8');
const num = (name) => {
  const m = new RegExp(name + String.raw`\s*=\s*(0x[0-9A-Fa-f]+|\d+)`).exec(header);
  assert(m, name + ' in the header');
  return Number(m[1]);
};
const loopAE = num('kLoopIdAE'), updateAE = num('kUpdateIdAE'), offsetAE = num('kCallOffsetAE');
num('kLoopIdSE'); num('kUpdateIdSE'); num('kCallOffsetSE');
// The header asks for both IDs before it uses either, and never with the lookup that stops the game.
assert(/const auto found = HasIds\(\{ loopId, updateId \}\);/.test(header), 'both IDs checked first');
assert(!/REL::ID\(|RELOCATION_ID\(|REL::Relocation</.test(header), 'no failing lookup');
assert((header.match(/id2offset\(/g) || []).length === 2, 'id2offset only after the check');
assert(/#if __has_include\(<REL\/IDDB\.h>\)\s*using AddressLibrary = REL::IDDB;\s*using IdsByOffset = REL::Offset2ID;\s*#else\s*using AddressLibrary = REL::IDDatabase;\s*using IdsByOffset = REL::IDDatabase::Offset2ID;\s*#endif/.test(header), 'builds on older and newer CommonLibSSE-NG');
assert(!/REL::IDDB::|REL::Offset2ID ids/.test(header), 'only through the aliases');
assert(header.includes('const bool atOffset = code[0] == 0xE8 &&') && header.includes('if (inGameTarget && target != update) {'), 'the call and its target are checked');
// DHUB-82: SE and VR too. VR is tried (with its Address Library, keyed by SE's IDs); where the call isn't at its
// offset it's found in the main loop by its target, and with no single such call nothing is written.
assert(!header.includes("Skyrim VR isn't supported"), 'VR is tried');
assert(/const auto runtime = REL::Module::IsVR\(\) \? Runtime::VR : REL::Module::IsAE\(\) \? Runtime::AE : Runtime::SE;/.test(header), 'the runtime decides the IDs');
assert(header.includes('const auto at = FindUpdateCall(reinterpret_cast<const std::uint8_t*>(loop), kLoopScanBytes, loop, update);') &&
       header.includes('if (at == kNoCall) {'), 'found by its target when not at its offset, or nothing written');
num('kCallOffsetVR');
// The first line on each install says which game and which relocations, before anything can fail.
{
  const install = header.slice(header.indexOf('inline bool InstallHook(std::string& a_why)'));
  const line = install.indexOf('SKSE::log::info("{}: game-thread pump: game {}.{}.{}, relocations {}", s.name, game.major(), game.minor(), game.patch(), RuntimeName(runtime));');
  assert(line > 0 && line < install.indexOf('HasIds('), 'the game and its relocations are logged first');
}

// AE 1.6.1170's library: CommonLibSSE-NG ships it in its tests, or name another with DOVAH_ADDRESS_LIBRARY.
const library = process.env.DOVAH_ADDRESS_LIBRARY || path.join(__dirname, '..', 'lib', 'commonlibsse-ng', 'tests', 'REL', 'versionlib-1-6-1170-0.bin');
if (!fs.existsSync(library)) {
  console.log('SKIP pump relocations: no address library at ' + library + ' (set DOVAH_ADDRESS_LIBRARY)');
  process.exit(0);
}
function load(file) {
  const b = fs.readFileSync(file);
  let p = 0;
  const i32 = () => { const v = b.readInt32LE(p); p += 4; return v; };
  const u8 = () => b[p++];
  const u16 = () => { const v = b.readUInt16LE(p); p += 2; return v; };
  const u32 = () => { const v = b.readUInt32LE(p); p += 4; return v; };
  const u64 = () => { const v = Number(b.readBigUInt64LE(p)); p += 8; return v; };
  const format = i32();
  assert(format === 1 || format === 2, 'an address library in format 1 (SE) or 2 (AE)');
  const version = [i32(), i32(), i32(), i32()];
  const nameLength = i32();
  p += nameLength;
  const pointerSize = i32(), count = i32();
  const ids = new Map();
  let prevId = 0, prevOffset = 0;
  for (let n = 0; n < count; ++n) {
    const type = u8(), lo = type & 0xF, hi = type >> 4;
    let id, offset;
    switch (lo) {
      case 0: id = u64(); break; case 1: id = prevId + 1; break; case 2: id = prevId + u8(); break; case 3: id = prevId - u8(); break;
      case 4: id = prevId + u16(); break; case 5: id = prevId - u16(); break; case 6: id = u16(); break; case 7: id = u32(); break;
      default: throw new Error('bad id type ' + lo);
    }
    const base = (hi & 8) ? Math.floor(prevOffset / pointerSize) : prevOffset;
    switch (hi & 7) {
      case 0: offset = u64(); break; case 1: offset = base + 1; break; case 2: offset = base + u8(); break; case 3: offset = base - u8(); break;
      case 4: offset = base + u16(); break; case 5: offset = base - u16(); break; case 6: offset = u16(); break; case 7: offset = u32(); break;
    }
    if (hi & 8) offset *= pointerSize;
    ids.set(id, offset);
    prevId = id;
    prevOffset = offset;
  }
  return { version: version.join('.'), ids };
}
const lib = load(library);
assert.equal(lib.version, '1.6.1170.0', 'the 1.6.1170 library');
assert(lib.ids.has(loopAE), `ID ${loopAE} (the main loop) is in the library`);
assert(lib.ids.has(updateAE), `ID ${updateAE} (Main::Update) is in the library`);
const loop = lib.ids.get(loopAE), update = lib.ids.get(updateAE);
let evidence = 'no crash logs here';
const logs = path.join(os.homedir(), 'Documents/My Games/Skyrim Special Edition/SKSE');
if (fs.existsSync(logs)) {
  const returnAt = `${loopAE}+0x${(offsetAE + 5).toString(16).toUpperCase()}`;
  const files = fs.readdirSync(logs).filter(f => /^crash-.*\.log$/.test(f));
  const seen = files.filter(f => fs.readFileSync(path.join(logs, f), 'utf8').includes(' -> ' + returnAt + '\t'));
  if (files.length) evidence = `${seen.length} of ${files.length} crash logs return to ${returnAt}`;
  if (seen.length) {
    const text = fs.readFileSync(path.join(logs, seen[0]), 'utf8');
    assert(text.includes('Skyrim SSE v1.6.1170'), 'from 1.6.1170');
    const rva = (loop + offsetAE + 5).toString(16).toUpperCase().padStart(7, '0');
    assert(text.includes('SkyrimSE.exe+' + rva + ' -> ' + returnAt), 'the library and the crash log agree on the address');
  }
}
// SE 1.5.97's library (CommonLibSSE-NG ships one in its tests): both of SE's IDs are in it.
let se = 'no SE 1.5.97 address library here';
const seLibrary = process.env.DOVAH_ADDRESS_LIBRARY_SE || path.join(__dirname, '..', 'lib', 'commonlibsse-ng', 'tests', 'REL', 'version-1-5-97-0.bin');
if (fs.existsSync(seLibrary)) {
  const seLib = load(seLibrary);
  const loopSE = num('kLoopIdSE'), updateSE = num('kUpdateIdSE');
  assert.equal(seLib.version, '1.5.97.0', 'the 1.5.97 library');
  assert(seLib.ids.has(loopSE) && seLib.ids.has(updateSE), `IDs ${loopSE} and ${updateSE} are in the 1.5.97 library`);
  se = `SE 1.5.97's library has ${loopSE} (SkyrimSE.exe+0x${seLib.ids.get(loopSE).toString(16)}) and ${updateSE} (+0x${seLib.ids.get(updateSE).toString(16)})`;
}
console.log(`PASS pump relocations: ${se};  IDs ${loopAE} (main loop, SkyrimSE.exe+0x${loop.toString(16)}, call at +0x${offsetAE.toString(16)}) and ${updateAE} (Main::Update, +0x${update.toString(16)}) are in the ${lib.version} address library (${lib.ids.size} IDs); ${evidence}`);
