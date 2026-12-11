// DHUB-126 (TEAM-RULES, 16 Nov): only the mod's own files ship. The release checks every entry of the finished zip
// against tools/zip-allowlist.txt and stops on anything else, naming it. Run here on zips made for the test: DovahHub's
// own entries pass, and one stray entry of each kind is refused.
const assert = require('node:assert/strict');
const fs = require('node:fs'), path = require('node:path');
const { spawnSync } = require('node:child_process');
const release = fs.readFileSync('scripts/release.ps1', 'utf8').replace(/\r\n/g, '\n');

const zipped = release.indexOf('Write-ReleaseZip $stage $zip');
const check = release.indexOf('python -I tools/zip-allowlist-check.py tools/zip-allowlist.txt $zip');
assert(zipped > 0 && check > zipped, 'the finished zip is checked against the allowlist');
assert(/zip-allowlist\.txt \$zip\s*if \(\$LASTEXITCODE -ne 0\) \{\s*Remove-Item -LiteralPath \$zip -Force\s*throw/.test(release), 'a stray entry deletes the zip and stops the release');

// The notices of the code DovahHub includes ship beside its licence, one section for each library.
const pack = fs.readFileSync('scripts/package.ps1', 'utf8');
assert(pack.includes("'..\\THIRD_PARTY_NOTICES.txt') -Destination (Join-Path $outputRoot 'SKSE\\Plugins\\DovahHub-THIRD_PARTY_NOTICES.txt')"), 'the third-party notices are packaged');
const notices = fs.readFileSync('THIRD_PARTY_NOTICES.txt', 'utf8');
for (const name of ['CommonLibSSE-NG', 'nlohmann/json', 'miniz', 'cpp-httplib', 'Magelight UI API header', 'Meridian UI API headers', 'spdlog', 'DirectXTK', 'DirectXMath']) {
  assert(new RegExp('-{78}\\r?\\n\\r?\\n' + name.replace(/[/.]/g, '\\$&') + '\\r?\\n').test(notices), name + ' has its section');
}
// DHUB-215: and Heraldry's lunasvg and plutovg (11 in all)
for (const name of ['lunasvg 2.4.0 (Heraldry)', 'plutovg 1.3.3 (Heraldry; and the copy bundled with lunasvg 2.4.0)']) assert(notices.includes('-'.repeat(78) + (notices.includes('\r\n') ? '\r\n\r\n' : '\n\n') + name), name + ' has its section');
// DHUB-217: and Keepsakes' MinHook (BSD-2-Clause) and stb (its MIT alternative makes 12)
for (const name of ['MinHook 1.3.4 (Keepsakes)', 'stb_truetype 1.26, stb_image 2.30 and stb_image_write 1.16 (Keepsakes)']) assert(notices.includes('-'.repeat(78) + (notices.includes('\r\n') ? '\r\n\r\n' : '\n\n') + name), name + ' has its section');
assert.equal((notices.match(/Permission is hereby granted/g) || []).length, 12, 'each MIT licence in full');
// TEAM-RULES: the CommonLibSSE-NG licence is the one of the commit DovahHub is built against (the submodule's pin),
// named, and quoted exactly. A new pin fails this until the notices are made again from it.
const pin = spawnSync('git', ['ls-tree', 'HEAD', 'lib/commonlibsse-ng'], { encoding: 'utf8' }).stdout.split(/\s+/)[2];
assert(/^[0-9a-f]{40}$/.test(pin), 'the CommonLibSSE-NG pin is read');
assert(notices.includes('Built against commit ' + pin + '.'), 'the notices name the pinned commit ' + pin);
const flat = notices.replace(/\r\n/g, '\n');
for (const file of ['EXCEPTIONS.md', 'COPYING', 'licenses/LICENSE-MIT']) {
  const text = spawnSync('git', ['-C', 'lib/commonlibsse-ng', 'show', pin + ':' + file], { encoding: 'utf8' }).stdout.replace(/\r\n/g, '\n').replace(/^\n+|\n+$/g, '');
  assert(text.length > 100 && flat.includes(text), file + ' at the pinned commit is quoted exactly');
}
assert(flat.includes('GPL-3.0-or-later WITH Modding Exception AND GPL-3.0 Linking'), 'and its licence named as its README names it');

fs.mkdirSync('build', { recursive: true });
const dir = fs.mkdtempSync(path.join('build', 'allowlist-test-'));
try {
  const make = (name, entries) => {
    const file = path.join(dir, name);
    const script = 'import sys, zipfile, json\nwith zipfile.ZipFile(sys.argv[1], "w") as z:\n    for n in json.loads(sys.argv[2]): z.writestr(n, b"x")\n';
    const made = spawnSync('python', ['-I', '-c', script, file, JSON.stringify(entries)], { encoding: 'utf8' });
    assert.equal(made.status, 0, made.stderr);
    return file;
  };
  const run = file => spawnSync('python', ['-I', 'tools/zip-allowlist-check.py', 'tools/zip-allowlist.txt', file], { encoding: 'utf8' });
  // DovahHub's own entries, one of each kind it ships.
  const own = ['DovahHub.esp', 'SKSE/Plugins/DovahHub.dll', 'SKSE/Plugins/DovahHub.pdb', 'SKSE/Plugins/DovahHub-LICENSE.txt', 'SKSE/Plugins/DovahHub-EXCEPTIONS.md', 'SKSE/Plugins/DovahHub-THIRD_PARTY_NOTICES.txt',
    'SKSE/Plugins/DovahHub-README.md', 'SKSE/Plugins/DovahHub-CHANGELOG.md',  // DHUB-233
    'PrismaUI/views/DovahHub/index.html', 'PrismaUI/views/DovahHub/people-goods.js', 'PrismaUI/views/DovahHub/hearth-shell.css', 'PrismaUI/views/DovahHub/manifest.webmanifest',
    'PrismaUI/views/DovahHub/art/landscape.svg', 'PrismaUI/views/DovahHub/art/app-icon-192.png', 'PrismaUI/views/DovahHub/fonts/BarlowCondensed-Regular.ttf',
    'PrismaUI/views/DovahHub/fonts/OFL-NotoSansCJK.txt', 'PrismaUI/views/DovahHub/theme/dovah-theme.css', 'PrismaUI/views/DovahHub/theme/fonts/OFL-BarlowCondensed.txt',
    'PrismaUI/views/DovahHub/translations/fr.js', 'PrismaUI/views/DovahHub/modules/story.module',
    // DHUB-215: Heraldry's plugin, page, charge packs' folder, meshes, physics and textures
    'DovahHeraldry.esp', 'PrismaUI/views/DovahHub/modules/heraldry/index.html', 'PrismaUI/views/DovahHub/modules/heraldry/herald.js',
    'PrismaUI/views/DovahHub/modules/heraldry/herald.css', 'SKSE/Plugins/DovahHeraldry/Charges/Making a charge pack.txt',
    'SKSE/Plugins/DovahHeraldry/Charges/Samples/key.svg', 'SKSE/Plugins/DovahHeraldry/Charges/Samples/pack.json',
    'meshes/DovahHeraldry/Cape.nif', 'meshes/DovahHeraldry/Cape.xml', 'textures/DovahHeraldry/linen_n.dds',
    // DHUB-217: Keepsakes' plugin, page, data folder, script, meshes and textures
    'DovahHubKeepsakes.esp', 'PrismaUI/views/DovahHub/modules/keepsakes/index.html', 'PrismaUI/views/DovahHub/modules/keepsakes/keepsakes.js',
    'PrismaUI/views/DovahHub/modules/keepsakes/locales.js', 'SKSE/Plugins/DovahHubKeepsakes/PosterSpots.json',
    'SKSE/Plugins/DovahHubKeepsakes/fonts/NotoSansCJKjp-Regular-subset.otf', 'SKSE/Plugins/DovahHubKeepsakes/fonts/OFL-NotoSansCJK.txt',
    'Scripts/DKS_GuestQuest.pex', 'Source/Scripts/DKS_GuestQuest.psc', 'meshes/DovahHubKeepsakes/Plaque.nif', 'textures/DovahHubKeepsakes/oak.dds'];
  let result = run(make('own.zip', own));
  assert.equal(result.status, 0, 'DovahHub\'s own entries pass: ' + result.stdout);
  const strays = {
    'a PO document': 'docs/CONCERNS.md',
    'a note at the top': 'NOTES.md',
    'a note inside DovahHub\'s own page folder': 'PrismaUI/views/DovahHub/notes.txt',
    'another mod\'s Hub page': 'PrismaUI/views/DovahHub/modules/camp/index.html',
    'another mod\'s DLL': 'SKSE/Plugins/DovahCamp.dll',
    'a dev ini override': 'SKSE/Plugins/DovahHub.ini',
    'a log': 'SKSE/Plugins/DovahHub.log',
    'a .git folder': '.git/config',
    'a test file': 'tests/people-roles.cpp',
    'the texture renderer\'s by-product': 'textures/DovahHeraldry/banner.bmp',
    'a Heraldry page note': 'PrismaUI/views/DovahHub/modules/heraldry/notes.txt',
    'the old DovahHeraldry DLL': 'SKSE/Plugins/DovahHeraldry.dll',
    // DHUB-217
    'the old DovahHub Keepsakes DLL': 'SKSE/Plugins/DovahHubKeepsakes.dll',
    'Keepsakes\' old ini': 'SKSE/Plugins/DovahHubKeepsakes.ini',
    'another Papyrus script': 'Scripts/Other.pex',
    'the textures\' raw drawings': 'textures/DovahHubKeepsakes/raw/oak.dds',
  };
  // (A name with '\\' is refused too; Python on Windows can't write one, and Write-ReleaseZip refuses it first.)
  for (const [what, entry] of Object.entries(strays)) {
    result = run(make('stray.zip', own.concat([entry])));
    assert.equal(result.status, 1, what + ' (' + entry + ') stops the release');
    assert(result.stdout.includes(entry + ' is not one of the mod\'s own files'), what + ': the entry is named');
  }
  // A real release zip, named by DOVAH_CHECK_ZIP, passes as it is.
  const real = process.env.DOVAH_CHECK_ZIP || '';
  if (real && fs.existsSync(real)) assert.equal(run(real).status, 0, path.basename(real) + ' passes');
} finally {
  fs.rmSync(dir, { recursive: true, force: true });
}
console.log('PASS zip allowlist: the release checks every entry; DovahHub\'s own pass, and one stray entry of each kind (a PO document, notes, another mod\'s page or DLL, an ini, a log, .git, a test) is refused and named');
