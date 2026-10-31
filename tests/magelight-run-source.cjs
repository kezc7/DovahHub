// Fixes from the first Magelight run: the museum goes in pages, people are named as the game shows
// them, Magelight cuts the 3D hole itself, and module tabs without a DovahMenu entry get one.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const main = fs.readFileSync('src/main.cpp', 'utf8');
const page = fs.readFileSync('web/index.html', 'utf8');
const css = fs.readFileSync('web/hearth-shell.css', 'utf8');
const host = fs.readFileSync('src/ModuleHost.cpp', 'utf8');
const magelight = fs.readFileSync('src/host/MagelightView.cpp', 'utf8');
const web = fs.readFileSync('src/WebAccess.cpp', 'utf8');
const family = fs.readFileSync('src/Family.cpp', 'utf8');

// Museum: one call per page of items, each tagged with its send; the page waits for the last.
const museum = main.slice(main.indexOf('    void SendMuseum('), main.indexOf('    void OnWebGetMuseum('));
assert(main.includes('constexpr std::size_t kMuseumPageItems = 400;'));
assert(/for \(std::size_t page = 0; page < pages; \+\+page\)[\s\S]*ExecuteJavaScript\(view, script\.c_str\(\)\);\s*\}/.test(museum));
assert(museum.includes('\\"send\\":{},\\"page\\":{},\\"pages\\":{}'));
const handler = page.slice(page.indexOf('    window.dovahhubSetMuseum = function'), page.indexOf('    // The tab shows only when'));
assert(handler.includes('if (museumIncoming.received < pages) return;'));
assert(handler.indexOf('museumIncoming.received < pages') < handler.indexOf('museumLoaded = true;'));
assert(handler.includes("window.wfTrace('museum page '") && handler.includes("window.wfTrace('museum received: '"));

// Names: the reference's own name wherever a person is named.
assert(fs.readFileSync('src/pch.h', 'utf8').includes('inline const char* PersonName(RE::TESObjectREFR* a_ref)'));
for (const file of ['src/main.cpp', 'src/Together.cpp', 'src/Talk.cpp', 'src/Biography.cpp', 'src/Family.cpp']) {
  assert(!/\bactor->GetName\(\)/.test(fs.readFileSync(file, 'utf8')), file);
}
// A Fertility child without an actor slot binds to the one loaded Fertility Mode actor of that shown name.
assert(family.includes('std::string_view(file->GetFilename())=="Fertility Mode.esm"') && family.includes('if (!added) it->second=0;'));
assert(family.indexOf('spawned.find(m.name)') < family.indexOf('if (m.actor && !uniqueActors.insert(m.actor).second)'));

// Magelight: the host cuts the hole and the shell drops its mask; PrismaUI keeps the mask.
assert(magelight.includes('g_api->QueryCapability("cutout") != 1') && magelight.includes('g_api->SetViewCutout(a_view, a_x, a_y, a_w, a_h)'));
assert(web.includes('bool SetCutout(') && /kInGameOnly = \{[\s\S]*"dovahhubSetCutout"[\s\S]*\};/.test(web));
assert(main.includes('{ "dovahhubSetCutout", OnWebSetCutout }'));
assert(css.includes('html.is-native-3d.is-host-cutout .hearth-shell { -webkit-mask-image: none; mask-image: none; }'));
const hole = page.slice(page.indexOf('    function updateNative3DHole()'), page.indexOf('    function sendPreviewRect('));
assert(!hole.includes("setProperty('--hole-"), 'every hole goes through setHole');
assert(!main.includes("until the PrismaUI port's phase 3"));

// DovahMenu: a "DovahHub > tab" entry only for a module without its own (it asks, or is page-only),
// synced as modules come and go.
assert(host.includes('if (module.tab.empty() || !module.menuRow || g_menu.entries.contains(module.handle))'));
assert(fs.readFileSync('src/ModuleRegistry.cpp', 'utf8').includes('module.menuRow = a_fromManifest || (Covers(a_desc, offsetof(Desc, menuRow), sizeof(Desc::menuRow)) && a_desc->menuRow);'));
assert(host.includes('const std::string name = "DovahHub \\xE2\\x80\\xBA " + module.tab;'));
assert((host.match(/SyncMenu\(\);/g) || []).length >= 4);
console.log('PASS museum in pages, shown names, Magelight cutout, DovahMenu module entries');
