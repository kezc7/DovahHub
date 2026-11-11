// DHUB-19 / DHUB-10: a full-body copy logs, per hair shape, live against copy: alpha property,
// shader flags, textures, hair tint and whether its skin bones lie outside its own tree, and the
// fields that differ. Diagnostics only: the cause is to be read from the playtest log before any fix.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const main = require('./lib/source.cjs').readSource('src/main.cpp');
const details = main.slice(main.indexOf('    std::map<std::string, HairDetail> HairDetails('), main.indexOf('    void LogBodyHair('));
for (const field of ['alphaProperty', 'alphaFlags', 'alphaThreshold', 'lighting->flags.underlying()', 'Texture::kDiffuse', 'Texture::kNormal', 'tintColor', 'skinInstance', 'rendererData'])
  assert(details.includes(field), 'reads ' + field);
assert(details.includes('{} bone(s), {} in this tree, {} outside'), 'skin bones counted inside and outside the shape\'s own tree');
for (const line of ['hair detail live {}: alpha {}; shader flags {}; diffuse {}; normal {}; tint {}; skin {}',
                    'hair detail copy {}: alpha {}; shader flags {}; diffuse {}; normal {}; tint {}; skin {}; renderer data {}',
                    'hair differences {}: {}', 'hair differences {}: missing from the copy'])
  assert(details.includes(line), 'logs: ' + line);
const body = main.slice(main.indexOf('    void LogBodyHair('), main.indexOf('    bool LoadPersonBody('));
assert(body.includes('LogHairDetails(a_actor ? a_actor->GetFormID() : 0, a_live, a_copy);'), 'every new body copy logs the hair details');
assert(!/->(?:SetAppCulled|SetTexture|SetFlags|alphaFlags\s*=)/.test(details), 'read only: nothing is changed');
console.log('PASS hair details: live and copied hair shapes compared field by field in the log, read only');
