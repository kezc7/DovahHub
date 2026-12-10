// TEAM-RULES: DovahFollowerControl's .pex header tools, copied unchanged (tools/SOURCE pins each by SHA-256) and kept
// byte for byte (-text). DHUB-217: Keepsakes ships one Papyrus script, so the release checks its zip holds exactly that
// one, clean (no --allow-none).
const assert = require('node:assert/strict');
const fs = require('node:fs'), crypto = require('node:crypto');
const source = fs.readFileSync('tools/SOURCE', 'utf8').split(/\r?\n/).filter(line => line && !line.startsWith('#'));
// FR-REL-01: DovahCamp's zip-user-scan.py (DCAMP-12) is the third, copied the same way.
const from = { 'pex-header.py': ['61986ee', 'DovahFollowerControl'], 'test-pex-header.py': ['61986ee', 'DovahFollowerControl'], 'zip-user-scan.py': ['d665e39', 'DovahCamp'], 'rich-header.py': ['ebd7d9b', 'DovahCamp'] };
assert(source.length === 4, 'four tools named');
for (const line of source) {
  const [file, commit, repo, sha] = line.trim().split(/\s+/);
  assert(from[file] && commit === from[file][0] && repo === from[file][1], file + ' from ' + (from[file] || []).join(' '));
  assert(crypto.createHash('sha256').update(fs.readFileSync('tools/' + file)).digest('hex') === sha, file + ' is the copy named, byte for byte');
  assert(fs.readFileSync('.gitattributes', 'utf8').includes('tools/' + file + ' -text'), file + ' is never converted on checkout');
}
const release = fs.readFileSync('scripts/release.ps1', 'utf8');
// DHUB-189: isolated (-I) like the other checks, and a failure deletes the zip.
assert(release.includes('python -I tools/test-pex-header.py') && /\$pexOutput = & python -I tools\/pex-header\.py check \$zip 2>&1/.test(release), 'the release runs the tool\'s tests, then checks the zip');
assert(!/pex-header\.py check --allow-none/.test(release), 'the zip must hold its script');
assert(/if \(\$LASTEXITCODE -ne 0 -or -not \(\$pexOutput -match '\^pex headers: 1 of 1 \\\.pex files clean'\)\) \{\s*Remove-Item -LiteralPath \$zip -Force/.test(release), 'a failed pex check, or any count but one, deletes the zip');
assert(!/^\s*python (?!-I)/m.test(release), 'every python call in the release is isolated');
console.log('PASS pex tools: DovahFollowerControl 61986ee and DovahCamp d665e39 and ebd7d9b copies pinned by hash, kept byte for byte, run on every release zip');
