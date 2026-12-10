// DHUB-142 (TEAM-RULES): the released DLL and its PDB name no folder on the machine that built them. release.ps1 builds
// through a drive made for it in the suite's layout (src\DovahHub the repository, pkgs xmake's folder, on the first free
// letter), maps the sources and the packages' headers to \src\DovahHub\... and \pkgs\packages\... with the compiler's
// path map, has the DLL name its PDB without a folder, checks that the PDB still loads and names functions, and scans the
// zip. The scan is run here on zips made for the test.
const assert = require('node:assert/strict');
const fs = require('node:fs'), path = require('node:path');
const { spawnSync } = require('node:child_process');

const release = fs.readFileSync('scripts/release.ps1', 'utf8');

// The drive: the suite's layout beside the package folder, the first free letter, tried again if another build takes it.
assert(release.includes("$neutralHolder = [IO.Path]::GetFullPath((Join-Path ([IO.Path]::GetPathRoot($root)) 'xmake-global\\neutral-roots\\DovahHub'))"), 'the drive\'s folder sits beside the package folder');
assert(release.includes("@((Join-Path $neutralHolder 'src\\DovahHub'), $root)") && release.includes("@((Join-Path $neutralHolder 'pkgs'), $globalDir)"), 'its two links: src\\DovahHub and pkgs');
assert(/foreach \(\$letter in 'W', 'V', 'U'/.test(release) && /foreach \(\$attempt in 1\.\.5\)/.test(release), 'the first free letter, tried again when another build takes it');
assert(/throw "\$Link is in the way of the build drive's link/.test(release), 'anything but its own link in the way stops the release');
assert(/\[IO\.Directory\]::Delete\(\$Link, \$false\)/.test(release) && !/Remove-Item[^\n]*\$Link/.test(release), 'a link is removed as a link, never followed');
const made = release.indexOf('$buildDrive = New-BuildDrive $neutralHolder');
const configure = release.indexOf('xmake f -P $buildRoot -y');
assert(made > 0 && configure > made, 'the drive is made before the configure');
assert(/finally \{[\s\S]*if \(\$buildDrive\) \{\s*subst \$buildDrive \/d\s*\}\s*foreach \(\$link in \$junctions\) \{\s*Remove-BuildJunction \$link/.test(release), 'the drive and the links this run made are removed, whatever happens');
assert(release.includes('$buildRoot = "$buildDrive\\src\\DovahHub"'), 'xmake builds the repository from the drive');
for (const [name, value] of [['XMAKE_PKG_INSTALLDIR', '"$buildDrive\\pkgs\\packages"'], ['XMAKE_PKG_CACHEDIR', '"$buildDrive\\pkgs\\cache"']]) {
  const at = release.indexOf('$env:' + name + ' = ' + value);
  assert(at > made && at < configure, name + ' is on the drive, before the configure');
}
assert(release.includes('$buildTemp = "$buildDrive\\pkgs\\tmp"'), 'and the temporary folder');
// Every xmake command runs from the drive.
assert(!/xmake (f|clean|build|run) -P \$root/.test(release), 'no xmake command uses the real folder');
for (const command of ['xmake f -P $buildRoot', 'xmake clean -P $buildRoot', 'xmake build -P $buildRoot', 'xmake run -P $buildRoot dhub-pump-tests']) {
  const at = release.indexOf(command);
  assert(at > 0 && release.lastIndexOf('Push-Location $buildRoot', at) > release.lastIndexOf('Pop-Location', at), command + ' runs from the drive');
}

// The flags: the compiler maps the source folders and the packages (not the whole repository: cl opens its /Fd and /Fp
// files under the mapped name), the linker names the PDB by file name.
const cx = (release.match(/cx = "([^"]+)"/) || [])[1] || '';
const sh = (release.match(/sh = "([^"]+)"/) || [])[1] || '';
assert(cx.includes('/experimental:deterministic'), '/pathmap needs the compiler\'s deterministic mode');
for (const map of ['$buildRoot\\src=\\src\\DovahHub\\src', '$buildRoot\\lib=\\src\\DovahHub\\lib', '$buildRoot\\build\\.gens=\\src\\DovahHub\\build\\.gens', '$buildDrive\\pkgs\\packages=\\pkgs\\packages']) {
  assert(cx.includes('/pathmap:' + map), 'the compiler maps ' + map);
}
assert(!/\/pathmap:\$buildRoot=/.test(cx) && !/\/pathmap:\$buildRoot\\build=/.test(cx), 'the build folder itself is not mapped for the compiler');
assert(!/[\x00-\x09\x0b\x0c\x0e-\x1f]/.test(release), 'no control characters in the script');
assert(sh.includes('/PDBALTPATH:%_PDB%'), 'the DLL names its PDB without a folder');
assert(sh.includes('/EXPERIMENTAL:DETERMINISTIC') && sh.includes('/PATHMAP:$buildRoot=\\src\\DovahHub'), 'the linker\'s working folder is mapped too');
assert(/xmake f -P \$buildRoot -y [^\n]*"--cxflags=\$\(\$neutralFlags\.cx\)" "--shflags=\$\(\$neutralFlags\.sh\)"/.test(release), 'the configure passes both');

// The checks: the PDB loads and names functions before the zip is written; the zip is scanned after, and a hit deletes it.
const match = release.indexOf('python -I tools/pdb-match.py');
const symbols = release.indexOf("python -I tools/pdb-symbols.py (Join-Path $stage 'SKSE\\Plugins\\DovahHub.dll')");
const zipped = release.indexOf('Write-ReleaseZip $stage $zip');
assert(symbols > match && symbols < zipped && /tools\/pdb-symbols\.py[^\n]*\n\s*if \(\$LASTEXITCODE -ne 0\) \{\s*throw/.test(release), 'a PDB that doesn\'t load or name functions stops the release before the zip');
const scan = release.indexOf('python -I tools/pdb-paths.py $zip');
assert(scan > zipped && /tools\/pdb-paths\.py \$zip\s*if \(\$LASTEXITCODE -ne 0\) \{\s*Remove-Item -LiteralPath \$zip -Force\s*throw/.test(release), 'the zip is scanned, and a hit deletes it and fails');

// The scan, on zips made for the test.
const dir = fs.mkdtempSync(path.join('build', 'pdb-paths-test-'));
try {
  const make = (name, entries) => {
    const file = path.join(dir, name);
    const script = 'import sys, zipfile\n' +
      'with zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_DEFLATED) as z:\n' +
      '    for i in range(2, len(sys.argv), 2): z.writestr(sys.argv[i], bytes.fromhex(sys.argv[i + 1]))\n';
    const args = [file];
    for (const [entry, bytes] of entries) args.push(entry, bytes.toString('hex'));
    assert.equal(spawnSync('python', ['-I', '-c', script, ...args]).status, 0);
    return file;
  };
  const scanZip = file => spawnSync('python', ['-I', 'tools/pdb-paths.py', file], { encoding: 'utf8' });
  const ascii = text => Buffer.from(text + '\0', 'latin1');
  const wide = text => Buffer.from(text + '\0', 'utf16le');
  const clean = Buffer.concat([
    ascii('C:\\Program Files (x86)\\Microsoft Visual Studio\\2022\\BuildTools\\VC\\Tools\\MSVC\\14.44.35207\\include\\vector'),
    ascii('C:\\Program Files (x86)\\Windows Kits\\10\\Include\\10.0.26100.0\\um\\Windows.h'),
    ascii('D:\\a\\_work\\1\\s\\src\\vctools\\crt\\vcruntime\\src\\eh\\throw.cpp'),
    wide('d:\\os\\obj\\amd64fre\\x.obj'),
    // The build drive's layout, on two different letters (the build takes whichever is free).
    ascii('W:\\src\\DovahHub\\build\\.objs\\DovahHub\\windows\\x64\\release\\src\\main.cpp.obj'),
    ascii('U:\\pkgs\\packages\\s\\spdlog\\v1.16.0\\lib\\spdlog.lib'),
    wide('W:\\pkgs\\tmp\\lnk{1234}.tmp'),
    ascii('\\src\\DovahHub\\src\\main.cpp'),
    // A long command line kept in pieces, and binary data that happens to read like a drive.
    ascii(' -I"C:\\Program Files'),
    ascii('W:\\src'),
    // The linker's own command line, with its path map.
    ascii(' /PATHMAP:W:\\src\\DovahHub=\\src\\DovahHub -libpath:"W:\\pkgs\\packages\\s\\spdlog\\lib"'),
    Buffer.from([0x39, 0x11, 0x6b, 0x3a, 0x2f, 0x00, 0x26, 0xef, 0x4b, 0x3a, 0x2f, 0x77, 0xed, 0x0c]),
    // DHUB-214: a type record's hash in 0.99.37's PDB, "g:/3P" then 0xA1
    Buffer.from([0x84, 0x67, 0x3a, 0x2f, 0x33, 0x50, 0xa1, 0x16]),
  ]);
  const ok = make('clean.zip', [['SKSE/Plugins/DovahHub.dll', ascii('\\src\\DovahHub\\src\\Hub.cpp')], ['SKSE/Plugins/DovahHub.pdb', clean], ['DovahHub.esp', ascii('K:\\Development\\not scanned')]]);
  let result = scanZip(ok);
  assert.equal(result.status, 0, 'the toolchain, Microsoft\'s build folders, the build drive\'s layout and binary noise pass: ' + result.stdout);
  assert(result.stdout.includes('(PASS)'), 'and it says so');
  for (const [what, bytes, entry] of [
    ['the repository\'s real folder', ascii('K:\\Development\\DovahHub\\src\\main.cpp'), 'SKSE/Plugins/DovahHub.dll'],
    ['xmake\'s real package folder, as UTF-16', wide('K:\\xmake-global\\DovahHub\\packages\\s\\spdlog\\x.h'), 'SKSE/Plugins/DovahHub.pdb'],
    ['another mod\'s layout', ascii('W:\\src\\Keepsakes\\build\\x.obj'), 'SKSE/Plugins/DovahHub.pdb'],
    ['a drive root outside the layout', ascii('V:\\build\\.objs\\x.obj'), 'SKSE/Plugins/DovahHub.pdb'],
    ['a package object built outside the layout', ascii('V:\\cache\\2611\\s\\spdlog\\v1.16.0\\source\\x.obj'), 'SKSE/Plugins/DovahHub.pdb'],
    ['a real folder after a command-line option', ascii(' /PATHMAP:K:\\Development\\DovahHub=\\src\\DovahHub'), 'SKSE/Plugins/DovahHub.pdb'],
    ['a user folder', ascii('C:\\Users\\someone\\AppData\\Local\\x.obj'), 'SKSE/Plugins/DovahHub.pdb'],
  ]) {
    result = scanZip(make('hit.zip', [[entry, Buffer.concat([clean, bytes])]]));
    assert.equal(result.status, 1, what + ' fails the scan');
    assert(/<- not allowed/.test(result.stdout) && result.stdout.includes('(FAIL)'), what + ' is named: ' + result.stdout);
  }
  fs.writeFileSync(path.join(dir, 'broken.zip'), 'not a zip');
  assert.equal(scanZip(path.join(dir, 'broken.zip')).status, 2, 'a zip that can\'t be read fails');
} finally {
  fs.rmSync(dir, { recursive: true, force: true });
}
console.log('PASS release neutral paths: built through a drive in the suite\'s layout, sources and packages mapped by the compiler, the DLL names its PDB by file name, the PDB still loads with function names, and a DLL or PDB naming a real folder deletes the zip');
