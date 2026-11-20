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
  'src/host/PrismaUI_API.h': 'PrismaUI API header'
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
assert(/DovahHub-THIRD_PARTY_NOTICES\.txt/.test(pack), 'packaged');
console.log('PASS notices: every bundled library and API header named, licence files in full, CommonLibSSE-NG at the commit built, fonts with their OFL');
