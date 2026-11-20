// DHUB-131: DovahHub.pdb ships beside the DLL. The release build makes it (/Zi with /DEBUG, still /OPT:REF and /OPT:ICF
// at the same optimisation), package.ps1 stages it or stops, release.ps1 checks it is this DLL's debug file before
// zipping, and the user scan reads it. tools/pdb-match.py is checked here on a DLL and a PDB made for the test.
const assert = require('node:assert/strict');
const fs = require('node:fs'), path = require('node:path');
const { spawnSync } = require('node:child_process');

const xmake = fs.readFileSync('xmake.lua', 'utf8');
const release = fs.readFileSync('scripts/release.ps1', 'utf8');
const pack = fs.readFileSync('scripts/package.ps1', 'utf8');

// The DovahHub target, up to the next target.
const hub = xmake.slice(xmake.indexOf("target('DovahHub')"), xmake.indexOf("target('DovahHubPrismaProbe')"));
assert(/\n\s*set_symbols\('debug'\)/.test(hub), 'DovahHub builds with debug symbols, in release too');
// Release mode's own optimisation and strip (/OPT:REF, /OPT:ICF) stay: nothing overrides them.
assert(!/set_optimize|set_strip|add_ldflags|add_shflags|\/OPT:|\/INCREMENTAL/i.test(hub.replace(/--[^\n]*/g, '')), 'optimisation and the linker\'s REF and ICF are left to release mode');
assert(/xmake f -P \$buildRoot -y [^\n]*-m release /.test(release), 'the release is still built in release mode');

// package.ps1: the PDB is required and copied beside the DLL.
assert(/\$pdb = Join-Path \$buildRoot 'DovahHub\.pdb'/.test(pack), 'package.ps1 takes the build\'s DovahHub.pdb');
assert(/if \(!\(Test-Path -LiteralPath \$pdb\)\) \{\s*throw/.test(pack), 'and stops without it');
assert(pack.includes("Copy-Item -LiteralPath $pdb -Destination (Join-Path $outputRoot 'SKSE\\Plugins\\DovahHub.pdb') -Force"), 'staged at SKSE/Plugins/DovahHub.pdb');
assert(pack.indexOf('DovahHub.pdb') < pack.indexOf('zip-user-scan.py'), 'before package.ps1\'s own user scan');
// release.ps1: matched before the zip is written; the zip's user scan reads every entry, the PDB with them.
const match = release.indexOf("python -I tools/pdb-match.py (Join-Path $stage 'SKSE\\Plugins\\DovahHub.dll') (Join-Path $stage 'SKSE\\Plugins\\DovahHub.pdb')");
assert(match > 0 && match < release.indexOf('Write-ReleaseZip $stage $zip'), 'the PDB is matched to the DLL before anything is zipped');
assert(/tools\/pdb-match\.py[^\n]*\n\s*if \(\$LASTEXITCODE -ne 0\) \{\s*throw/.test(release), 'a mismatch, or a missing PDB, stops the release');
assert(fs.readFileSync('tools/zip-allowlist.txt', 'utf8').split(/\r?\n/).includes('SKSE/Plugins/DovahHub.pdb'), 'the allowlist lets it in');

fs.mkdirSync('build', { recursive: true });
const dir = fs.mkdtempSync(path.join('build', 'pdb-match-test-'));
try {
  const guid = Buffer.from('00112233445566778899aabbccddeeff', 'hex');
  // A PE32+ DLL with one section holding a debug directory and its CodeView record.
  const dll = ({ id = guid, age = 1, codeview = true } = {}) => {
    const b = Buffer.alloc(0x400);
    b.write('MZ', 0, 'latin1');
    b.writeUInt32LE(0x80, 0x3C);
    b.write('PE\0\0', 0x80, 'latin1');
    const coff = 0x84;
    b.writeUInt16LE(0x8664, coff);
    b.writeUInt16LE(1, coff + 2);           // one section
    b.writeUInt16LE(240, coff + 16);        // optional header size
    const opt = coff + 20;
    b.writeUInt16LE(0x20B, opt);
    b.writeUInt32LE(16, opt + 108);         // 16 data directories
    b.writeUInt32LE(0x1000, opt + 112 + 6 * 8); // debug directory RVA
    b.writeUInt32LE(28, opt + 112 + 6 * 8 + 4);
    const section = opt + 240;
    b.write('.rdata', section, 'latin1');
    b.writeUInt32LE(0x200, section + 8);    // virtual size
    b.writeUInt32LE(0x1000, section + 12);  // virtual address
    b.writeUInt32LE(0x200, section + 16);   // raw size
    b.writeUInt32LE(0x200, section + 20);   // raw pointer
    const entry = 0x200, record = 0x240, name = 'X:\\build\\DovahHub.pdb\0';
    b.writeUInt32LE(codeview ? 2 : 13, entry + 12);
    b.writeUInt32LE(24 + name.length, entry + 16);
    b.writeUInt32LE(0x1040, entry + 20);
    b.writeUInt32LE(record, entry + 24);
    b.write('RSDS', record, 'latin1');
    id.copy(b, record + 4);
    b.writeUInt32LE(age, record + 20);
    b.write(name, record + 24, 'latin1');
    return b;
  };
  // An MSF 7.00 PDB, 512-byte blocks: superblock, two free-block maps, the block map, the directory, the info stream
  // (stream 1) and the DBI stream (stream 3).
  const pdb = ({ id = guid, age = 1 } = {}) => {
    const bs = 512, b = Buffer.alloc(bs * 7);
    b.write('Microsoft C/C++ MSF 7.00\r\n\x1aDS\0\0\0', 0, 'latin1');
    const dirWords = [4, 0, 28, 0, 64, 5, 6];
    [bs, 1, 7, dirWords.length * 4, 0, 3].forEach((v, i) => b.writeUInt32LE(v, 32 + i * 4));
    b.writeUInt32LE(4, 3 * bs);
    dirWords.forEach((v, i) => b.writeUInt32LE(v, 4 * bs + i * 4));
    b.writeUInt32LE(20000404, 5 * bs);
    b.writeUInt32LE(0x5f000000, 5 * bs + 4);
    b.writeUInt32LE(age, 5 * bs + 8);
    id.copy(b, 5 * bs + 12);
    b.writeInt32LE(-1, 6 * bs);
    b.writeUInt32LE(19990903, 6 * bs + 4);
    b.writeUInt32LE(age, 6 * bs + 8);
    return b;
  };
  const check = (d, p) => {
    const dllFile = path.join(dir, 'DovahHub.dll'), pdbFile = path.join(dir, 'DovahHub.pdb');
    fs.writeFileSync(dllFile, d);
    fs.writeFileSync(pdbFile, p);
    return spawnSync('python', ['-I', 'tools/pdb-match.py', dllFile, pdbFile], { encoding: 'utf8' });
  };
  let result = check(dll(), pdb());
  assert.equal(result.status, 0, 'the same GUID and age match: ' + result.stdout);
  assert(result.stdout.includes('DovahHub.pdb {33221100-5544-7766-8899-aabbccddeeff} age 1'), 'and are named: ' + result.stdout);
  const other = Buffer.from(guid); other[15] ^= 1;
  assert.equal(check(dll(), pdb({ id: other })).status, 1, 'another build\'s PDB (GUID) fails');
  assert.equal(check(dll({ age: 2 }), pdb()).status, 1, 'an older link of the same PDB (age) fails');
  assert.equal(check(dll({ codeview: false }), pdb()).status, 2, 'a DLL naming no PDB fails');
  assert.equal(check(dll(), Buffer.from('not a pdb')).status, 2, 'a file that isn\'t a PDB fails');
  assert.equal(check(dll(), pdb().subarray(0, 512 * 4)).status, 2, 'a cut-short PDB fails');

  // The user scan reads a .pdb entry like any other: a user-folder path in it fails the zip.
  const zip = path.join(dir, 'hit.zip');
  const script = 'import sys, zipfile\n' +
    'with zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_DEFLATED) as z:\n' +
    '    z.writestr("SKSE/Plugins/DovahHub.pdb", bytes.fromhex(sys.argv[2]))\n';
  const planted = Buffer.concat([pdb(), Buffer.from('c:\\users\\someone\\include\\x.h', 'utf16le')]);
  assert.equal(spawnSync('python', ['-I', '-c', script, zip, planted.toString('hex')]).status, 0);
  result = spawnSync('python', ['-I', 'tools/zip-user-scan.py', zip], { encoding: 'utf8' });
  assert.equal(result.status, 1, 'a user-folder path inside the PDB fails the scan');
  assert(result.stdout.includes('SKSE/Plugins/DovahHub.pdb'), 'and names the PDB');
} finally {
  fs.rmSync(dir, { recursive: true, force: true });
}
console.log('PASS release PDB: DovahHub builds with debug symbols at release optimisation, package.ps1 stages DovahHub.pdb or stops, release.ps1 matches it to the DLL (GUID and age) before zipping, and the user scan reads it');
