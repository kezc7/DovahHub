// DHUB-140: two ways game text or a page call could take the game down, closed before the public beta.
// - nlohmann's strict dump() throws on a byte that isn't UTF-8, and DovahHub writes game text (subtitles, names,
//   plugin file names) into its co-save and page replies: a load order with cp1251 or cp1252 names crashed each save.
//   Every dump() in DovahHub's own code now replaces such a byte (U+FFFD), as Atlas, Ledger and Loadouts already did.
// - A page call that throws ran outside any catch (Magelight sends it to the pump directly; PrismaUI calls it on its
//   own thread). Both hosts now log and drop it.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const read = f => fs.readFileSync(f, 'utf8').replace(/\r\n/g, '\n');

const sources = [];
(function walk(dir) {
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const full = path.join(dir, entry.name);
    if (entry.isDirectory()) { if (entry.name !== 'third_party') walk(full); }
    else if (/\.(h|cpp|inc)$/.test(entry.name)) sources.push(full);
  }
})('src');
let replaced = 0;
let menuDumps = 0;
for (const file of sources) {
  const text = read(file);
  for (const match of text.matchAll(/\.dump\(([^)]*)\)/g)) {
    // DHUB-214: the list of mod menus writes JSON with its own small writer (src/features/menu/core/Json.cpp), which never
    // throws and puts U+FFFD for a byte that isn't UTF-8 (checked below and in tests/menu/main.cpp)
    if (file.split(path.sep).join('/').startsWith('src/features/menu/') && match[1] === '') { menuDumps += 1; continue; }
    assert(/error_handler_t::replace/.test(match[1]), file + ': dump(' + match[1] + ') replaces bytes that aren\'t UTF-8');
    replaced += 1;
  }
}
assert(replaced >= 50, 'the dumps were found (' + replaced + ')');
const menuJson = read('src/features/menu/core/Json.cpp');
assert(menuDumps > 0 && /a_out \+= "\\\\ufffd";/.test(menuJson) && !/throw\b/.test(menuJson.slice(menuJson.indexOf('void Json::dumpTo'))),
  'the list\'s JSON writer puts U+FFFD for a byte that isn\'t UTF-8 and never throws');

const magelight = read('src/host/MagelightView.cpp');
assert(/void RunOnGameThread\(void\* a_user\)\s*\{[^}]*try \{\s*if \([^\n]*AcceptPage\(call->epoch\)\) \{\s*const [^\n]*PageCall scope\(call->epoch\);\s*call->callback\(call->argument\.c_str\(\)\);[^]*?RejectPageCall\([^;]*;\s*\}\s*\} catch \(const std::exception& e\)/.test(magelight), 'Magelight: a page call is caught');
const prisma = read('src/host/HostView.cpp');
assert(/void SafeListener\(const char\* a_argument\)\s*\{\s*try \{\s*if \([^\n]*PageEpoch\(\)\) \{\s*const [^\n]*PageCall scope\(epoch\);\s*g_slotCallbacks\[I\]\(a_argument\);[^]*?RejectPageCall\([^;]*;\s*\}\s*\} catch \(const std::exception& e\)/.test(prisma), 'PrismaUI: each listener is called through a catching thunk');
assert(/callback = kSafeListeners\[g_slotsUsed\+\+\];[\s\S]*?_prisma->RegisterJSListener\(a_view, a_name, callback\);/.test(prisma), 'PrismaUI: the thunk is what is registered');
const main = read('src/main.cpp');
const listeners = (main.match(/\{ "dovahhub[A-Za-z]+", /g) || []).length;
assert(listeners > 0 && listeners < 256, 'every listener has a slot (' + listeners + ' of 256)');
console.log('PASS release hardening: ' + replaced + ' dumps replace bytes that aren\'t UTF-8; page calls are caught on Magelight and PrismaUI (' + listeners + ' listeners, 256 slots)');
