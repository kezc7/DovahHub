// DHUB-239: the pictures DovahHub makes are written to SKSE/Plugins/DovahHub/pictures, never into the page's folder
// (PrismaUI/views/DovahHub), so under MO2 overwrite gets no PrismaUI folder. The start moves older ones there before
// anything reads them, and the page and the modules' pages get every one through the picture request.
'use strict';
const fs = require('node:fs'), assert = require('node:assert/strict');
const read = file => fs.readFileSync(file, 'utf8').replace(/\r\n/g, '\n');
const folders = read('src/PageFolders.cpp'), paths = read('src/PicturePaths.h'), pictures = read('src/Pictures.cpp');
const tabs = read('src/TabSwitches.cpp'), main = read('src/main.cpp'), map = read('src/hub/Map.inc');
const posters = read('src/features/keepsakes/PosterWalls.cpp'), page = read('web/index.html');

// The folders: beside DovahHub.ini, one table for the four kinds the request serves.
assert(/GetPictureDirectory\(\)\s*\{\s*return GetDovahHubModuleDirectory\(\) \/ "DovahHub" \/ "pictures";/.test(folders), 'pictures sit in SKSE/Plugins/DovahHub/pictures');
for (const [getter, name] of [['GetPortraitDirectory', 'portraits'], ['GetMapDirectory', 'maps'], ['GetStoryPhotoDirectory', 'story-photos'], ['GetKeptPosterDirectory', 'keepsakes']]) {
  assert(new RegExp(getter + '\\(\\)\\s*\\{\\s*return DovahHub::PicturePaths::FolderUnder\\(GetPictureDirectory\\(\\), "' + name + '"\\);').test(folders), getter + ' is ' + name + ' under the pictures folder');
}
assert(paths.includes('kFolders[] = { "portraits", "maps", "story-photos", "keepsakes" }'), 'the request serves the four folders');
assert(/DovahHub::PicturePaths::Parse\(path, GetPictureDirectory\(\)\)/.test(pictures) && !/GetWritableWebDirectory/.test(pictures), 'the request reads only the pictures folder');
assert(!/fine under PrismaUI/.test(folders), 'the page-folder log line no longer explains overwrite\'s copy as pictures that belong there');

// Every writer uses the new folders; nothing DovahHub makes is joined to the page folder any more.
assert(/request\.outputDirectory = GetMapDirectory\(\);/.test(map), 'the map is drawn into pictures/maps');
assert(/Scrapbook::Configure\(\{ \[\]\(\) \{ return GetPictureDirectory\(\); \}/.test(main), 'story photos go to pictures/story-photos');
assert(/MadeFolder\(\) \{ return DovahHub::PageFolders::GetKeptPosterDirectory\(\); \}/.test(posters) && !posters.includes('PrismaUI/views/DovahHub/modules/keepsakes/made'), 'kept posters go to pictures/keepsakes');
assert(posters.includes('json::Value::Str("keepsakes/" + k.picture)'), 'the Keepsakes tab asks for keepsakes/<file>');
for (const file of fs.readdirSync('src', { recursive: true }).filter(f => /\.(?:cpp|h|inc)$/.test(f))) {
  const text = read('src/' + file.replace(/\\/g, '/'));
  assert(!/GetWritableWebDirectory\(\)\s*\/\s*"(?:portraits|maps|story-photos)"/.test(text) || file.replace(/\\/g, '/') === 'TabSwitches.cpp', file + ' writes a picture into the page folder');
  assert(!/current_path\(\)[^;\n]*PrismaUI\/views\/DovahHub/.test(text), file + ' writes into the page folder by the game folder');
}

// The one-time move: at plugin load, before the save steps, the Wayframe carry-over and everything at data load.
const load = main.slice(main.indexOf('SKSE::Init(a_skse);'));
assert(/Boundary::Run\("moving the pictures out of the page folder", \[\]\(\) \{ DovahHub::TabSwitches::MovePicturesOutOfPageFolder\(\); \}\);\s*RegisterSaveLifecycle\(\);[^\n]*\n\s*CarryOverFromWayframe\(\);/.test(load), 'the move runs first at plugin load');
// DHUB-240: the rules and the moving are shared with the module captures' move, above MovePicturesOutOfPageFolder.
const move = tabs.slice(tabs.indexOf('// DHUB-239: versions up to 0.99.44'));
for (const from of ['oldWeb / "portraits", "portraits"', 'oldWeb / "maps", "maps"', 'oldWeb / "story-photos", "story-photos"',
  'oldKeepsakes ? fs::path{} : oldWeb / "modules" / "keepsakes" / "made", "keepsakes"']) {
  assert(move.includes('{ ' + from + ' }'), 'the move takes ' + from);
}
// The old DovahHubKeepsakes.dll reads its kept posters from the page folder: they stay while it's installed, and the
// tab still shows its modules/keepsakes/made/ paths directly.
assert(/const bool oldKeepsakes = fs::exists\(GetDovahHubModuleDirectory\(\) \/ "DovahHubKeepsakes\.dll", error\);/.test(move), 'the old Keepsakes DLL keeps its posters where it reads them');
assert(/\^modules\\\/keepsakes\\\/made\\\/\[A-Za-z0-9\._-\]\+\$\/\.test\(item\.picture\)\) \{[^}]*img\.src = item\.picture;/.test(read('web/modules/keepsakes/keepsakes.js')), 'the old DLL\'s poster paths still load directly');
assert(/pictures \/ "older-copies" \/ fs::path\(kind\.name\)/.test(move), 'a replaced copy is kept in older-copies');
assert(/IsInside\(real, ownMod\) && !IsInside\(real, modsFolder\)/.test(move), 'a file in a mod\'s own folder, DovahHub\'s included, is never removed');
assert(/if \(IsInside\(served, a_folder\)\) \{\s*return false;/.test(move), 'DovahHub\'s page folder and the folders above it are never removed');
assert(/RemoveEmptyFolders\(folder, L"PrismaUI", rules\.mayRemoveFolder\)/.test(move), 'emptied old folders go, up to PrismaUI');
assert(/copyFolder\(oldWeb \/ "portraits", GetPortraitDirectory\(\)\);\s*copyFolder\(oldWeb \/ "maps", GetMapDirectory\(\)\);/.test(tabs), 'Wayframe\'s pictures are carried to the new folders');

// The page: one helper for every script, the same four folders, and no direct load left in the scripts that had one.
assert(page.includes('const PICTURE_PATH = /^((maps|portraits|story-photos|keepsakes)|modules\\/[a-z0-9_-]{1,32}(\\/captures)?)\\/[A-Za-z0-9._-]+$/;'), 'the page asks for the same four folders, and the modules\' captures (DHUB-240)');
assert(/window\.DovahHubPictures = Object\.freeze\(\{[\s\S]{0,200}load: loadPicture,\s*show: showPicture,/.test(page), 'the helper is on window for the other scripts');
const scripts = {
  'web/family.js': /window\.DovahHubPictures\.show\(img, member\.portrait,/,
  'web/homes.js': /window\.DovahHubPictures\.show\(img, picture, missing\)/,
  'web/story.js': /DovahHubPictures\.show\(picture, row\.photo, gone\)[\s\S]*DovahHubPictures\.show\(picture, photo\.photo, gone\)[\s\S]*DovahHubPictures\.show\(face, state\.cardPicture,/,
  'web/modules/keepsakes/keepsakes.js': /root\.DovahHubPictures\.show\(img, item\.picture,/,
  'web/card.js': /if \(pictures && pictures\.isPicture\(src\)\) pictures\.load\(src, decode, fresh\);/,
  'web/companion-hud-edit.js': /onImageMissing: askFace\(function \(\) \{ return previewCard; \}\)[\s\S]*onImageMissing: askFace\(function \(\) \{ return card; \}\)/,
};
for (const [file, pattern] of Object.entries(scripts)) assert(pattern.test(read(file)), file + ' gets its pictures through DovahHubPictures');
for (const file of Object.keys(scripts)) {
  const text = file.endsWith('keepsakes.js') ? read(file).replace(/\/\/ The old DovahHubKeepsakes\.dll[^\n]*\n\s*img\.src = item\.picture;/, '') : read(file);
  assert(!/\.src = (?:member\.portrait|picture|row\.photo|photo\.photo|item\.picture|state\.cardPicture)\b/.test(text), file + ' still loads a picture by its path');
}
// DHUB-248, DHUB-249: every request is answered (a rejected path with null), each reply carries the page's request id.
const rejected = pictures.slice(pictures.indexOf('if (!wanted) {'), pictures.indexOf('const generation = g_characterGeneration.load();'));
assert(rejected.includes('"dataUrl\\":null" + idField') && rejected.includes('reply(script.c_str());') && rejected.includes('return;'), 'a rejected path is answered not found');
assert((pictures.match(/idField \+ "\}\);"|null" \+ idField \+ "\}\);"/g) || []).length === 3, 'all three replies carry the request id');
console.log('PASS picture folders: made pictures go to SKSE/Plugins/DovahHub/pictures, moved there once at start, and the page asks native for each');
