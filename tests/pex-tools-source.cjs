// TEAM-RULES: DovahFollowerControl's .pex header tools, copied unchanged (tools/SOURCE pins each by SHA-256) and kept
// byte for byte (-text). DovahHub ships no Papyrus scripts, so the release checks its zip with --allow-none.
const assert = require('node:assert/strict');
const fs = require('node:fs'), crypto = require('node:crypto');
const source = fs.readFileSync('tools/SOURCE', 'utf8').split(/\r?\n/).filter(line => line && !line.startsWith('#'));
assert(source.length === 2, 'two tools named');
for (const line of source) {
  const [file, commit, repo, sha] = line.trim().split(/\s+/);
  assert(commit === '61986ee' && repo === 'DovahFollowerControl', file + ' from DovahFollowerControl 61986ee');
  assert(crypto.createHash('sha256').update(fs.readFileSync('tools/' + file)).digest('hex') === sha, file + ' is the copy named, byte for byte');
  assert(fs.readFileSync('.gitattributes', 'utf8').includes('tools/' + file + ' -text'), file + ' is never converted on checkout');
}
const release = fs.readFileSync('scripts/release.ps1', 'utf8');
assert(release.includes('python tools/test-pex-header.py') && /python tools\/pex-header\.py check --allow-none \$zip/.test(release), 'the release runs the tool\'s tests, then checks the zip');
console.log('PASS pex tools: DovahFollowerControl 61986ee copies pinned by hash, kept byte for byte, run on every release zip');
