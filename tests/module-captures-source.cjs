// DHUB-240: a module's 3D preview captures (DovahHub_API.h CapturePreview) leave DovahHub's page folder, as DHUB-239's
// pictures did, so under Mod Organizer overwrite gets no PrismaUI folder. DovahHub's own and an API 1.1 module's (built
// that sets ModuleDesc::apiMinor = kApiMinor, or a module.json with "apiMinor": 1) go to SKSE/Plugins/DovahHub/pictures/modules/<id>/ and
// reach the page through the picture request; an API 1.0 module's stay in the page folder, so an old module keeps
// working. 1.1 is asked for (ModuleDesc::apiMinor = kApiMinor), never assumed: DovahStable 0.3.42 builds the capture's
// path from the page folder itself, so a copy of the new header alone mustn't move its pictures. tests/module-registry.cpp (the desc), module-previews.cpp (the tickets), picture-paths.cpp (the request) and
// picture-move.cpp (the move) run the rules; this checks they are wired in, and pins the header the suite copies.
'use strict';
const fs = require('node:fs'), assert = require('node:assert/strict'), crypto = require('node:crypto');
const read = file => fs.readFileSync(file, 'utf8').replace(/\r\n/g, '\n');
const header = read('src/api/DovahHub_API.h'), registry = read('src/ModuleRegistry.cpp'), registryH = read('src/ModuleRegistry.h');
const host = read('src/ModuleHost.cpp'), tabs = read('src/TabSwitches.cpp'), core = read('src/hub/Core.inc');
const surface = read('src/hub/PersonSurface.inc'), previews = read('src/hub/ModulePreviews.inc'), checks = read('src/SelfTestChecks.cpp');
const page = read('web/index.html'), modules = read('web/modules.js'), style = read('src/api/MODULE-STYLE.md');
const version = read('xmake.lua').match(/set_version\('(\d+)\.(\d+)\.(\d+)/).slice(1).map(Number);

// The header: API 1.1, the desc's last field 8 bytes wide (after the older desc's padding), and the host's number.
assert(header.includes('inline constexpr std::uint64_t kApiMinor = 1;'), 'API 1.1');
const desc = header.slice(header.indexOf('struct ModuleDesc'), header.indexOf('};', header.indexOf('struct ModuleDesc')));
assert(/bool menuRow;[\s\S]*std::uint64_t apiMinor = 0;\s*$/.test(desc), 'apiMinor is appended after menuRow, 0 until the module asks, 8 bytes wide');
const since = Number(header.match(/kHostWithCapturesInPictures = (\d+);/)[1]);
assert(since > 9947 && since <= version[0] * 10000 + version[1] * 100 + version[2], 'the host number is after 0.99.47 and no later than this version');
assert(header.includes('kPicturesFolder = "SKSE/Plugins/DovahHub/pictures/"') && header.includes('kPageFolder = "PrismaUI/views/DovahHub/"'), 'both folders, from Data');
assert(/CaptureFolder\(const DovahHubApi1\* api, std::uint64_t a_apiMinor\)\s*\{\s*return a_apiMinor >= 1 && HasCapturesInPictures\(api\) \? kPicturesFolder : kPageFolder;/.test(header), 'a module can tell where its file is');

// The registry reads it only when the desc's size covers it; module.json opts in; the rule is one function.
assert(/if \(Covers\(a_desc, offsetof\(Desc, apiMinor\), sizeof\(Desc::apiMinor\)\)\) \{\s*module\.apiMinor = a_desc->apiMinor;/.test(registry), 'an older desc is API 1.0');
assert(/return a_id == kOwnCaptures \|\| \(a_module && a_module->apiMinor >= 1\);/.test(registryH), 'DovahHub\'s own and API 1.1 modules use the pictures folder');
assert(/desc\.apiMinor = manifest\.contains\("apiMinor"\) && manifest\["apiMinor"\]\.is_number_unsigned\(\) \? manifest\["apiMinor"\]\.get<std::uint64_t>\(\) : 0;/.test(host), 'a page-only module is API 1.0 unless its module.json says 1');

// The capture: the ticket says which folder; the person surface writes the file the ticket names, in one line.
assert(previews.includes('g_moduleCaptures.Begin(entry->module, DovahHub::ModuleHost::CapturesInPictures(entry->module));'), 'each capture asks where');
assert(/CaptureFile\(std::uint64_t a_ticket\)\s*\{\s*return g_moduleCaptures\.FileOf\(a_ticket, ViewDirectory\(\), DovahHub::PageFolders::GetPictureDirectory\(\)\);/.test(core), 'the pictures folder, or the view folder for API 1.0');
assert(surface.includes('path = DovahHub::Core::CaptureFile(request.moduleTicket);') && !/ViewDirectory\(\)[^\n]*moduleTicket/.test(surface), 'no capture is joined to the view folder there');
// The self-test's capture: in the pictures folder, or it fails.
assert(/const auto path = Core::CaptureFile\(ticket\);[\s\S]{0,800}PictureMove::IsInside\(path, PageFolders::GetPictureDirectory\(\)\)[\s\S]{0,200}&& inPictures;/.test(checks), 'preview.capture checks its file is in the pictures folder');

// The move: DovahHub's own at the start with the other pictures; an API 1.1 module's when it registers, from either side.
const move = tabs.slice(tabs.indexOf('void MovePicturesOutOfPageFolder()'));
assert(move.includes('{ oldWeb / "modules" / std::string(DovahHub::Modules::kOwnCaptures) / "captures", "modules/" + std::string(DovahHub::Modules::kOwnCaptures) },'), 'DovahHub\'s own captures move at the start');
assert(/void MoveModuleCaptures\(std::string_view a_id\)\s*\{\s*if \(!DovahHub::Modules::IsSlug\(a_id\)[^\n]*\n\s*return;\s*\}\s*const std::string id\(a_id\);\s*MoveOldPictures\(\{ \{ GetWritableWebDirectory\(\) \/ "modules" \/ id \/ "captures", "modules\/" \+ id \} \}\);/.test(move), 'a module\'s captures move with the same rules');
assert(/if \(module && Modules::CapturesInPictures\(module->id, &\*module\)\) \{\s*DovahHub::Boundary::Run\("moving a module's captures", \[&module\]\(\) \{ TabSwitches::MoveModuleCaptures\(module->id\); \}\);/.test(host), 'an API 1.1 DLL module\'s captures move when it registers');
assert(/if \(desc\.apiMinor >= 1\) \{\s*TabSwitches::MoveModuleCaptures\(\*user\);/.test(host), 'and a page-only module\'s that asked for 1.1');
// The rules the move shares with DHUB-239 (tests/picture-folders-source.cjs checks them there too).
const rules = tabs.slice(tabs.indexOf('const RemoveRules& Rules()'), tabs.indexOf('void MoveOldPictures('));
assert(rules.includes('return !IsInside(real, ownMod) && !IsInside(real, modsFolder);'), 'nothing in a mod\'s own folder or the mods folder is removed');
assert(/if \(IsInside\(served, a_folder\)\) \{\s*return false;  \/\/ DovahHub's page folder or one above it/.test(rules), 'the served page folder is never removed');
assert(tabs.includes('DovahHub::PictureMove::MoveFolder(kind.from, pictures / fs::path(kind.name), pictures / "older-copies" / fs::path(kind.name), rules.hooks)'), 'the losing copy goes to older-copies/modules/<id>');

// The page: the request takes modules/<id>/<name> (and the old captures/ form); a module page shows one with showPicture.
assert(page.includes('modules\\/[a-z0-9_-]{1,32}(\\/captures)?)\\/[A-Za-z0-9._-]+$/;'), 'the page asks native for a module\'s capture');
assert(/showPicture: function \(element, path, onMissing\) \{ showModulePicture\(element, path, onMissing\); \},\s*loadPicture: function \(path\) \{ return loadModulePicture\(path\); \},/.test(modules), 'mod.showPicture and mod.loadPicture');
assert(/pictures\.load\(clean, function \(url\) \{ if \(url\) resolve\(url\); else asItIs\(\); \}\);/.test(modules) && modules.includes("resolve(clean.indexOf('/captures/') > 0 ? clean : null);"), 'an API 1.0 capture still in the page folder is used as it is');
assert(style.includes('mod.showPicture(img, path[, onMissing])') && style.includes('"apiMinor": 1'), 'MODULE-STYLE.md says how');

// The header the suite copies, pinned by the SHA-256 of its LF text, here and in src/api/SOURCE (where sibling mods read
// it): a change to it is a new pin in both places, and the siblings' copies are re-pinned when they take it.
const PIN = '51d70f1ed02425e27401cc31b90c97a7c0f6de2993b83574751cf354d9154048';
const sha = crypto.createHash('sha256').update(header).digest('hex');
assert.equal(sha, PIN, 'DovahHub_API.h is the pinned one (update the pin here and in src/api/SOURCE when the header changes)');
assert(new RegExp('^DovahHub_API\\.h\\s+DovahHub\\s+SHA-256 ' + PIN + '\\b', 'm').test(read('src/api/SOURCE')), 'src/api/SOURCE names the same hash');
console.log('PASS module captures: DovahHub\'s own and API 1.1 modules\' in SKSE/Plugins/DovahHub/pictures/modules/<id>, API 1.0 modules\' where they were, moved once, shown through the picture request; header pinned');
// DHUB-274: a capture (a portrait, the card, a module's preview) waits 4 frames ready in a row, counted apart from the
// 600 frames it may wait to be ready; a frame not ready starts the 4 again.
{
  const surface = require('node:fs').readFileSync('src/hub/PersonSurface.inc', 'utf8').replace(/\r\n/g, '\n');
  assert(surface.includes('int readyFrames = 0;'), 'a count of its own');
  assert(/if \(!ready\) \{\s*g_portraitRequest\.readyFrames = 0;\s*if \(\+\+g_portraitRequest\.frames > 600\) \{/.test(surface) &&
    surface.includes('if (++g_portraitRequest.readyFrames < 4) {') && !surface.includes('++g_portraitRequest.frames < 4'), 'the settle frames are ready frames in a row');
  console.log('PASS captures: 4 frames ready in a row before the picture');
}
// DHUB-274: readyFrames is the last field, so the requests made by position still fill the fields they did.
{
  const surface = require('node:fs').readFileSync('src/hub/PersonSurface.inc', 'utf8').replace(/\r\n/g, '\n');
  const body = surface.slice(surface.indexOf('struct PortraitRequest\n'), surface.indexOf('PortraitRequest g_portraitRequest;'));
  assert(/int readyFrames = 0;\s*\};\s*$/.test(body), 'readyFrames is the last field');
  console.log('PASS captures: readyFrames after every field a request fills by position');
}
