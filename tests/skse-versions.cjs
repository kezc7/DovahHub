// DHUB-283: SKSE loads DovahHub only on a game version its exported SKSEPlugin_Version block lists, so the release
// reads that block out of the built DLL (tools/skse-versions.py) and stops unless it names exactly 1.6.1170 and
// 1.7.104, in that order, with no version-independence bits and no "uses no structs" claim. Checked here on DLLs
// made for the test; tests/runtime-version-source.cjs checks the source that writes the block.
const assert = require('node:assert/strict');
const fs = require('node:fs'), path = require('node:path');
const { spawnSync } = require('node:child_process');

const release = fs.readFileSync('scripts/release.ps1', 'utf8');
const call = release.indexOf("python -I tools/skse-versions.py (Join-Path $stage 'SKSE\\Plugins\\DovahHub.dll') --expect 1.6.1170 1.7.104");
assert(call > 0 && call < release.indexOf('Write-ReleaseZip $stage $zip'), 'the release reads the DLL\'s versions before anything is zipped');
assert(/tools\/skse-versions\.py[^\n]*\n\s*if \(\$LASTEXITCODE -ne 0\) \{\s*throw/.test(release), 'and any other answer stops it');

// SKSE 2.3.1's own numbers (skse64_common/skse_version.h, MAKE_EXE_VERSION): the tool must agree with them.
const RUNTIME_1_6_1170 = 0x01064920, RUNTIME_1_7_104 = 0x01070680, RUNTIME_1_7_99 = 0x01070630;

fs.mkdirSync('build', { recursive: true });
const dir = fs.mkdtempSync(path.join('build', 'skse-versions-test-'));
try {
  // A PE32+ DLL with one section: an export directory naming one symbol, and the 0x350-byte block it points at.
  const dll = ({ versions = [RUNTIME_1_6_1170, RUNTIME_1_7_104], independence = 0, independenceEx = 2,
                 symbol = 'SKSEPlugin_Version', pe32plus = true } = {}) => {
    const b = Buffer.alloc(0x800);
    b.write('MZ', 0, 'latin1');
    b.writeUInt32LE(0x80, 0x3C);
    b.write('PE\0\0', 0x80, 'latin1');
    b.writeUInt16LE(0x8664, 0x84);
    b.writeUInt16LE(1, 0x86);         // one section
    b.writeUInt16LE(0xF0, 0x94);      // optional header size
    const optional = 0x98;
    b.writeUInt16LE(pe32plus ? 0x20B : 0x10B, optional);
    b.writeUInt32LE(0x1000, optional + 112);  // export directory RVA
    b.writeUInt32LE(0x60, optional + 116);
    const section = optional + 0xF0;
    b.write('.rdata', section, 'latin1');
    b.writeUInt32LE(0x600, section + 8);      // virtual size
    b.writeUInt32LE(0x1000, section + 12);    // virtual address
    b.writeUInt32LE(0x600, section + 16);     // raw size
    b.writeUInt32LE(0x200, section + 20);     // raw offset
    const at = (rva) => rva - 0x1000 + 0x200;
    b.writeUInt32LE(1, at(0x1000) + 20);      // functions
    b.writeUInt32LE(1, at(0x1000) + 24);      // names
    b.writeUInt32LE(0x1040, at(0x1000) + 28);
    b.writeUInt32LE(0x1044, at(0x1000) + 32);
    b.writeUInt32LE(0x1048, at(0x1000) + 36);
    b.writeUInt32LE(0x1100, at(0x1040));      // the symbol's RVA
    b.writeUInt32LE(0x1050, at(0x1044));      // its name's RVA
    b.writeUInt16LE(0, at(0x1048));
    b.write(symbol + '\0', at(0x1050), 'latin1');
    const block = at(0x1100);
    b.writeUInt32LE(1, block);                        // dataVersion
    b.writeUInt32LE((0 << 24) | (99 << 16) | (53 << 4), block + 4);
    b.write('DovahHub', block + 0x8, 'latin1');
    b.writeUInt32LE(independenceEx, block + 0x304);
    b.writeUInt32LE(independence, block + 0x308);
    versions.forEach((v, i) => b.writeUInt32LE(v, block + 0x30C + 4 * i));
    return b;
  };
  let n = 0;
  const run = (options, expect = ['1.6.1170', '1.7.104'], bytes = null) => {
    const file = path.join(dir, `t${n++}.dll`);
    fs.writeFileSync(file, bytes || dll(options));
    return spawnSync('python', ['-I', 'tools/skse-versions.py', file, '--expect', ...expect], { encoding: 'utf8' });
  };

  let r = run({});
  assert.equal(r.status, 0, r.stdout + r.stderr);
  assert(r.stdout.includes('plugin: DovahHub 0.99.53.0 (data version 1)'), r.stdout);
  assert(r.stdout.includes('compatibleVersions: 1.6.1170.0, 1.7.104.0'), 'SKSE\'s packed numbers read back as the two versions');
  assert(r.stdout.includes('PASS SKSE is told exactly 1.6.1170.0, 1.7.104.0'), r.stdout);
  assert.equal(run({ independenceEx: 0 }).status, 0, 'without CommonLib\'s format-5 marker too');

  const fails = (options, why, expect) => {
    const result = run(options, expect);
    assert.equal(result.status, 1, why + ': ' + result.stdout + result.stderr);
    assert(/^FAIL /m.test(result.stdout), why);
  };
  fails({ versions: [RUNTIME_1_6_1170] }, '1.6.1170 alone');
  fails({ versions: [RUNTIME_1_7_104] }, '1.7.104 alone');
  fails({ versions: [RUNTIME_1_7_104, RUNTIME_1_6_1170] }, 'the other order');
  fails({ versions: [RUNTIME_1_6_1170, RUNTIME_1_7_104, RUNTIME_1_7_99] }, 'a third version after them');
  fails({ versions: [RUNTIME_1_6_1170, 0, RUNTIME_1_7_104] }, 'a gap SKSE would stop at');
  fails({ versions: [] }, 'no version');
  fails({ independence: 1 }, 'Address Library independence');
  fails({ independence: 4 }, 'post-629 structs independence');
  fails({ independenceEx: 3 }, '"uses no structs"');
  fails({ independenceEx: 4 }, 'an unknown bit');
  fails({}, 'a different list asked for', ['1.6.1170']);

  const unreadable = (bytes, why) => assert.equal(run({}, undefined, bytes).status, 2, why);
  unreadable(dll({ symbol: 'SKSEPlugin_Load' }), 'no SKSEPlugin_Version export');
  unreadable(dll({ pe32plus: false }), 'not PE32+');
  unreadable(Buffer.from('not a dll'), 'not a PE file');
  unreadable(dll().subarray(0, 0x400), 'the block cut off');
  assert.equal(spawnSync('python', ['-I', 'tools/skse-versions.py', path.join(dir, 'missing.dll'), '--expect', '1.6.1170']).status, 2, 'a missing file');
  assert.equal(run({}, ['1.7']).status, 2, 'a version that isn\'t one');
} finally {
  fs.rmSync(dir, { recursive: true, force: true });
}
console.log('PASS skse versions: the built DLL must tell SKSE exactly 1.6.1170 and 1.7.104, with no independence bits');
