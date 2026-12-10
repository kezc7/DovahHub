// Every third-party piece built into DovahHub.dll or shipped beside it is named in THIRD_PARTY_NOTICES.txt (shipped as
// SKSE/Plugins/DovahHub-THIRD_PARTY_NOTICES.txt), and where it carries a licence file, that licence is there in full.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const read = f => fs.readFileSync(f, 'utf8').replace(/\r\n/g, '\n');
const notices = read('THIRD_PARTY_NOTICES.txt');
const pack = read('scripts/package.ps1');
const lines = text => text.split('\n').map(line => line.trimEnd()).join('\n').trim();

// Bundled source: each folder under src/third_party, and the hosts' API headers compiled in.
const pieces = {
  'src/third_party/nlohmann': 'nlohmann/json',
  'src/third_party/miniz': 'miniz',
  'src/third_party/httplib': 'cpp-httplib',
  'src/host/magelight/MagelightUI_API.h': 'Magelight UI API header',
  'src/MeridianUIAPI': 'Meridian UI API headers',
  'src/host/PrismaUI_API.h': 'PrismaUI API header',
  // DHUB-217: Keepsakes' libraries
  'src/third_party/minhook': 'MinHook 1.3.4 (Keepsakes): BSD-2-Clause',
  'src/third_party/stb': 'stb_truetype 1.26, stb_image 2.30 and stb_image_write 1.16 (Keepsakes): public domain or MIT'
};
for (const dir of fs.readdirSync('src/third_party')) assert(pieces['src/third_party/' + dir], 'src/third_party/' + dir + ' is listed here');
for (const [where, name] of Object.entries(pieces)) {
  assert(fs.existsSync(where), where + ' exists');
  assert(notices.includes('- ' + name), name + ' is in the notices\' list');
}
// Licence files beside bundled code, in full.
assert(notices.includes(lines(read('src/MeridianUIAPI/LICENSE-MIT'))), 'the Meridian headers\' MIT licence in full');
// CommonLibSSE-NG at the commit built against, and its packages.
const commit = require('node:child_process').execFileSync('git', ['-C', 'lib/commonlibsse-ng', 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim();
assert(notices.includes('Built against commit ' + commit + '.'), 'CommonLibSSE-NG at the submodule\'s commit');
for (const name of ['spdlog', 'DirectXTK', 'DirectXMath']) assert(notices.includes('\n' + name + '\nhttps://'), name + '\'s licence follows');
// The fonts' licences ship beside them.
for (const font of fs.readdirSync('web/fonts').filter(f => /\.(ttf|otf)$/.test(f))) {
  const family = /^(BarlowCondensed|NotoSansCJK)/.exec(font);
  assert(family && fs.existsSync('web/fonts/OFL-' + family[1] + '.txt'), font + ': its OFL licence beside it');
}
// DHUB-213: the Damage feature's fonts (its tab's, and those in its overlay SWF) with their OFL, shipped and named.
for (const font of fs.readdirSync('web/modules/damage/fonts').filter(f => /\.(ttf|otf)$/.test(f))) {
  assert(/^DovahDamage-(JP|KR|SC)\.otf$/.test(font) && fs.existsSync('web/modules/damage/fonts/OFL-NotoSansCJK.txt'), font + ': a Noto Sans CJK subset with its OFL beside it');
}
assert(fs.existsSync('web/theme/fonts/OFL-BarlowCondensed.txt') && fs.existsSync('web/fonts/OFL-NotoSansCJK.txt'), 'the overlay\'s fonts\' licences ship in fonts/');
assert(notices.includes('subsets of Barlow Condensed and Noto Sans CJK embedded in the overlay') && notices.includes('Interface/DovahDamage.swf'), 'the Damage feature\'s fonts are named');
// DHUB-215: Heraldry's libraries, in the list and in full, the FreeType acknowledgement the FTL asks for, and the
// XPMSSE credit word for word from DovahHeraldry's NOTICES.md (src/features/heraldry/NOTICES.md)
const heraldryNotices = read('src/features/heraldry/NOTICES.md').replace(/\r\n/g, '\n');
for (const name of ['lunasvg 2.4.0 (Heraldry): MIT.', 'plutovg 1.3.3 (Heraldry): MIT, with code derived from FreeType']) assert(notices.includes('- ' + name), name + ' is in the notices\' list');
for (const head of ['lunasvg 2.4.0 (Heraldry)\nhttps://github.com/sammycage/lunasvg', 'plutovg 1.3.3 (Heraldry; and the copy bundled with lunasvg 2.4.0)\nhttps://github.com/sammycage/plutovg'])
  assert(notices.includes(head), head.split('\n')[0] + '\'s licence follows');
assert((notices.match(/Portions of this software are copyright © 2000-2014 The FreeType Project \(www\.freetype\.org\)\. All rights reserved\./g) || []).length >= 2, 'the FreeType acknowledgement, in the introduction and its section');
assert(notices.includes('--- end of FTL.TXT ---'), 'the FTL in full');
const credit = heraldryNotices.slice(heraldryNotices.indexOf('XP32 Maximum Skeleton Special Extended - Modders Resource'), heraldryNotices.indexOf('https://www.nexusmods.com/skyrimspecialedition/mods/1988') + 56);
assert(credit.length > 100 && notices.includes(credit), 'the XPMSSE credit, word for word');
// DHUB-217: Keepsakes' MinHook licence and stb's, in full, and its fonts with their OFL beside them
assert(notices.includes(lines(read('src/third_party/minhook/LICENSE.txt'))), 'MinHook\'s licence in full');
const stbText = read('src/third_party/stb/stb_truetype.h');
assert(notices.includes(stbText.slice(stbText.lastIndexOf('This software is available under 2 licenses'), stbText.lastIndexOf('------------------------------------------------------------------------------\n*/')).trimEnd()), 'stb\'s licence in full');
for (const font of fs.readdirSync('src/features/keepsakes/data/fonts').filter(f => /\.(ttf|otf)$/.test(f))) {
  const family = /^(BarlowCondensed|NotoSansCJK)/.exec(font);
  assert(family && fs.existsSync('src/features/keepsakes/data/fonts/OFL-' + family[1] + '.txt'), 'Keepsakes\' ' + font + ': its OFL licence beside it');
}
assert(notices.includes('SKSE/Plugins/DovahHubKeepsakes/fonts/'), 'Keepsakes\' fonts are named');
assert(!notices.includes('b93280e'), 'no CommonLib b93280e entry: the features are built against DovahHub\'s copy');
assert(read('EXCEPTIONS.md').includes('including the code that came from DovahDamage'), 'DovahHub\'s exceptions cover the DovahDamage code (the player\'s Q7)');
assert(/DovahHub-THIRD_PARTY_NOTICES\.txt/.test(pack), 'packaged');
console.log('PASS notices: every bundled library and API header named, licence files in full, CommonLibSSE-NG at the commit built, fonts with their OFL');
