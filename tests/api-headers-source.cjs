// Sibling mods' headers in src/api are copies of a pushed commit, named in src/api/SOURCE and pinned here by the SHA-256
// of their LF text (TEAM-RULES: compare against the commit copied from, never the sibling's latest work).
const fs = require('node:fs'), assert = require('node:assert/strict'), crypto = require('node:crypto');
const sha = (file) => crypto.createHash('sha256').update(fs.readFileSync(file, 'utf8').replace(/\r\n/g, '\n')).digest('hex');
const source = fs.readFileSync('src/api/SOURCE', 'utf8');
const PINS = {
  // DHUB-93: DovahWheel 0.7.7's action registry.
  'DovahWheel_API.h': ['c36f651', 'DovahWheel', '40243cc22c70b72ac4492e044ce7c4063bc5324d1e3fcdf9171d62220cf489fb'],
};
for (const [file, [commit, repo, hash]] of Object.entries(PINS)) {
  assert(new RegExp('^' + file.replace('.', '\\.') + '\\s+' + commit + '\\s+' + repo, 'm').test(source), file + ' is named in SOURCE with ' + repo + ' ' + commit);
  assert.equal(sha('src/api/' + file), hash, file + ' is ' + repo + ' ' + commit + "'s copy");
}
console.log('PASS API headers: ' + Object.keys(PINS).length + ' sibling header(s) match the commits named in src/api/SOURCE');
