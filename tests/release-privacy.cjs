// FR-REL-01 (TEAM-RULES): the release builds with xmake's six folders outside the user's own folder, from clean, and
// fails on any zip entry that holds a user-folder path or the build user's name (tools/zip-user-scan.py, DovahCamp's).
// The scan is run here on zips made for the test: a clean one passes, and one planted hit of each kind fails it.
const assert = require('node:assert/strict');
const fs = require('node:fs'), path = require('node:path');
const { spawnSync } = require('node:child_process');

const release = fs.readFileSync('scripts/release.ps1', 'utf8');
const pack = fs.readFileSync('scripts/package.ps1', 'utf8');
// The six folders, set before anything is configured or built, and never under the user's folder.
const six = ['XMAKE_GLOBALDIR', 'XMAKE_PKG_INSTALLDIR', 'XMAKE_PKG_CACHEDIR', 'XMAKE_TMPDIR', 'TMP', 'TEMP'];
const configure = release.indexOf('xmake f -P $buildRoot -y');
assert(configure > 0, 'the release configures xmake itself');
for (const name of six) {
  const at = release.search(new RegExp('\\$env:' + name + ' = '));
  assert(at > 0 && at < configure, name + ' is set before xmake is configured');
}
assert(release.includes("$globalDir = [IO.Path]::GetFullPath((Join-Path ([IO.Path]::GetPathRoot($root)) 'xmake-global\\DovahHub'))"), 'DovahHub\'s own package folder, never a shared one');
assert(/Remove-Item Env:NoDefaultCurrentDirectoryInExePath/.test(release) && release.indexOf('NoDefaultCurrentDirectoryInExePath') < configure, 'the setting that hides CompileShaders.cmd is cleared before xmake runs');
assert(/\$env:TMP = \$buildTemp/.test(release) && /\$env:TEMP = \$buildTemp/.test(release), 'the compiler\'s temporary files go there too');
assert(/StartsWith\(\$userHome, \[StringComparison\]::OrdinalIgnoreCase\)[\s\S]{0,200}throw "The build must not run from, or keep xmake's packages in, the user's own folder/.test(release),
  'a global folder (or a repository) under the user\'s folder stops the build');
// TEAM-RULES: Visual Studio 2022 only, and the DLL's linker checked before anything is zipped.
assert(/xmake f -P \$buildRoot -y [^\n]*--vs=2022 /.test(release), 'configured for Visual Studio 2022');
assert(/\$linkerMajor -ne 14 -or \$linkerMinor -lt 40 -or \$linkerMinor -gt 49\) \{\s*throw/.test(release) && release.indexOf('$linkerMajor') < release.indexOf('Write-ReleaseZip $stage $zip'), 'a DLL not linked by MSVC 14.4x is never zipped');
assert(/xmake f -P \$buildRoot[^\n]*\n[\s\S]{0,1100}xmake clean -P \$buildRoot[\s\S]{0,800}xmake build -P \$buildRoot -y -j 6/.test(release), 'configured, cleaned, then built');
// TEAM-RULES: the lock file is never rewritten silently: committed before the configure, unchanged after it and after
// the build, or the release stops.
assert(!/git checkout -- xmake-requires\.lock/.test(release), 'the lock is never restored silently');
assert.equal((release.match(/git -C \$root diff --quiet -- xmake-requires\.lock\s*if \(\$LASTEXITCODE -ne 0\) \{\s*throw/g) || []).length, 3, 'checked before and after the configure, and after the build');
assert(release.indexOf('diff --quiet -- xmake-requires.lock') < release.indexOf('xmake f -P $buildRoot -y'), 'the first check comes before the configure');
// TEAM-RULES: every object Visual Studio 2022's, by the DLL's Rich header, before anything is zipped.
const rich = release.indexOf("python -I tools/rich-header.py (Join-Path $stage 'SKSE\\Plugins\\DovahHub.dll') --below 35700");
assert(rich > 0 && rich < release.indexOf('Write-ReleaseZip $stage $zip') && /--below 35700\s*if \(\$LASTEXITCODE -ne 0\) \{\s*throw/.test(release), 'an object from VS 2026 (or no Rich header) stops the release before the zip');
// Every zip is scanned, and a hit deletes it.
const zipped = release.indexOf('Write-ReleaseZip $stage $zip');
const scan = release.indexOf('python -I tools/zip-user-scan.py $zip');
assert(zipped > 0 && scan > zipped, 'the release zip is scanned after it is written');
assert(/python -I tools\/zip-user-scan\.py \$zip\s*if \(\$LASTEXITCODE -ne 0\) \{\s*Remove-Item -LiteralPath \$zip -Force\s*throw/.test(release), 'a hit (or a scan that can\'t run) deletes the zip and fails');
assert(/python -I \(Join-Path \$PSScriptRoot '\.\.\\tools\\zip-user-scan\.py'\) \$scanZip\s*if \(\$LASTEXITCODE -ne 0\) \{\s*throw/.test(pack), 'package.ps1 scans what it staged');
assert(pack.indexOf('zip-user-scan.py') < pack.indexOf('Write-Output "Packaged: $outputRoot"'), 'before it says it packaged');

// The tool itself, on zips made here. The name is read from the environment, as the tool reads it; never written
// into the repository.
const user = process.env.USERNAME || '';
assert(user.length >= 3, 'USERNAME is set (the scan needs it)');
// In build/, not the system temp folder: that is under the user's folder, and the tool prints each zip's path.
fs.mkdirSync('build', { recursive: true });
const dir = fs.mkdtempSync(path.join('build', 'user-scan-test-'));
try {
  const make = (name, entries) => {
    const file = path.join(dir, name);
    const script = 'import sys, zipfile, json\n' +
      'entries = json.loads(sys.argv[2])\n' +
      'with zipfile.ZipFile(sys.argv[1], "w") as z:\n' +
      '    for name, hexdata in entries: z.writestr(name, bytes.fromhex(hexdata))\n';
    const made = spawnSync('python', ['-I', '-c', script, file, JSON.stringify(entries.map(([n, b]) => [n, Buffer.from(b).toString('hex')]))], { encoding: 'utf8' });
    assert.equal(made.status, 0, made.stderr);
    return file;
  };
  const scanZip = file => spawnSync('python', ['-I', 'tools/zip-user-scan.py', file], { encoding: 'utf8' });
  const binary = text => Buffer.concat([Buffer.from([0x4d, 0x5a, 0, 0, 0xff]), text, Buffer.from([0, 0, 0x90])]);
  const clean = make('clean.zip', [['SKSE/Plugins/DovahHub.dll', binary(Buffer.from('X:\\work\\DovahHub\\src\\main.cpp'))], ['PrismaUI/views/DovahHub/index.html', Buffer.from('<html></html>')]]);
  let result = scanZip(clean);
  assert.equal(result.status, 0, 'a clean zip passes: ' + result.stdout);
  assert(!result.stdout.toLowerCase().includes(user.toLowerCase()), 'the name is never printed');
  const plants = {
    'a user-folder path in a binary': binary(Buffer.from('C:\\Users\\someone\\AppData\\Local\\.xmake\\packages\\s\\spdlog\\include\\spdlog.h')),
    'a user-folder path in UTF-16, forward slashes': binary(Buffer.from('d:/users/someone/x.h', 'utf16le')),
    'the build user\'s name': binary(Buffer.from('built by ' + user.toUpperCase())),
    'the build user\'s name in UTF-16': binary(Buffer.from(user, 'utf16le')),
  };
  for (const [what, bytes] of Object.entries(plants)) {
    const file = make('hit.zip', [['PrismaUI/views/DovahHub/index.html', Buffer.from('<html></html>')], ['SKSE/Plugins/DovahHub.dll', bytes]]);
    result = scanZip(file);
    assert.equal(result.status, 1, what + ' fails the scan');
    assert(result.stdout.includes('SKSE/Plugins/DovahHub.dll') && !result.stdout.toLowerCase().includes(user.toLowerCase()), what + ': the entry is named, the name never printed');
  }
  // The name in an entry's own name counts too.
  result = scanZip(make('named.zip', [['notes-' + user + '.txt', Buffer.from('x')]]));
  assert.equal(result.status, 1, 'an entry named after the user fails the scan');
  // No usable USERNAME: the scan would be half blind, so it fails rather than passing. (Set too short to look for,
  // since Windows hands a child its USERNAME even when the environment given leaves it out.)
  const env = { ...process.env, USERNAME: 'ab' };
  result = spawnSync('python', ['-I', 'tools/zip-user-scan.py', clean], { encoding: 'utf8', env });
  assert.equal(result.status, 2, 'no usable USERNAME: the scan fails');
  // The Rich-header tool on DLL headers made here: one tool entry each (product 0x0105, the compiler).
  const dll = (build, withRich = true) => {
    const bytes = Buffer.alloc(0x200);
    bytes.write('MZ', 0, 'latin1');
    bytes.writeUInt32LE(0x100, 0x3C);
    if (withRich) {
      const key = 0x1234abcd, at = 0x80;
      const words = [0x536E6144, 0, 0, 0, (0x0105 << 16 | build) >>> 0, 7];
      words.forEach((w, i) => bytes.writeUInt32LE((w ^ key) >>> 0, at + i * 4));
      bytes.write('Rich', at + words.length * 4, 'latin1');
      bytes.writeUInt32LE(key, at + words.length * 4 + 4);
    }
    bytes.write('PE\0\0', 0x100, 'latin1');
    const file = path.join(dir, 'build-' + build + (withRich ? '' : '-none') + '.dll');
    fs.writeFileSync(file, bytes);
    return spawnSync('python', ['-I', 'tools/rich-header.py', file, '--below', '35700'], { encoding: 'utf8' });
  };
  assert.equal(dll(35230).status, 0, 'VS 2022 14.44 (35230) passes');
  assert.equal(dll(33145).status, 0, 'older SDK and runtime entries pass');
  assert.equal(dll(36263).status, 1, 'VS 2026 (36263) fails');
  assert.equal(dll(35700).status, 1, '35700 itself fails');
  assert.equal(dll(35230, false).status, 2, 'no Rich header fails too');
} finally {
  fs.rmSync(dir, { recursive: true, force: true });
}
console.log('PASS release privacy: xmake\'s six folders set outside the user\'s folder before configuring, built from clean, every zip and package scanned; the scan passes a clean zip and fails a user path (plain, UTF-16, either slash), the user\'s name (in data or an entry name) and a missing USERNAME, without printing the name; its own package folder, and no VS 2026 object (Rich header) in the DLL');
