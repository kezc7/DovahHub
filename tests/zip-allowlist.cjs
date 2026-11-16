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
for (const name of ['CommonLibSSE-NG', 'nlohmann/json', 'miniz', 'cpp-httplib', 'Magelight UI API header', 'spdlog', 'DirectXTK', 'DirectXMath']) {
  assert(new RegExp('-{78}\\r?\\n\\r?\\n' + name.replace(/[/.]/g, '\\$&') + '\\r?\\n').test(notices), name + ' has its section');
}
assert.equal((notices.match(/Permission is hereby granted/g) || []).length, 8, 'each MIT licence in full');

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
    'PrismaUI/views/DovahHub/index.html', 'PrismaUI/views/DovahHub/people-goods.js', 'PrismaUI/views/DovahHub/hearth-shell.css', 'PrismaUI/views/DovahHub/manifest.webmanifest',
    'PrismaUI/views/DovahHub/art/landscape.svg', 'PrismaUI/views/DovahHub/art/app-icon-192.png', 'PrismaUI/views/DovahHub/fonts/BarlowCondensed-Regular.ttf',
    'PrismaUI/views/DovahHub/fonts/OFL-NotoSansCJK.txt', 'PrismaUI/views/DovahHub/theme/dovah-theme.css', 'PrismaUI/views/DovahHub/theme/fonts/OFL-BarlowCondensed.txt',
    'PrismaUI/views/DovahHub/translations/fr.js', 'PrismaUI/views/DovahHub/modules/story.module'];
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
  };
  // (A name with '\\' is refused too; Python on Windows can't write one, and Write-ReleaseZip refuses it first.)
  for (const [what, entry] of Object.entries(strays)) {
    result = run(make('stray.zip', own.concat([entry])));
    assert.equal(result.status, 1, what + ' (' + entry + ') stops the release');
    assert(result.stdout.includes(entry + ' is not one of the mod\'s own files'), what + ': the entry is named');
  }
  // The real 0.99.9 zip, when it's here, passes as it is.
  const real = path.join('..', 'Release Candidates', 'Next', 'DovahHub-v0.99.9-beta.zip');
  if (fs.existsSync(real)) assert.equal(run(real).status, 0, 'the 0.99.9 zip passes');
} finally {
  fs.rmSync(dir, { recursive: true, force: true });
}
console.log('PASS zip allowlist: the release checks every entry; DovahHub\'s own pass, and one stray entry of each kind (a PO document, notes, another mod\'s page or DLL, an ini, a log, .git, a test) is refused and named');
