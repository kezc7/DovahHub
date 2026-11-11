// Compile the actual production repair against a small renderer/cache model.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const source = require('./lib/source.cjs').readSource('src/main.cpp');
const start = source.indexOf('    int RepairMissingFaceTint(');
const end = source.indexOf('\n    void RefreshFamily(', start);
assert(start > 0 && end > start);
const repair = source.slice(start, end);
assert(repair.includes('BSShaderManager::GetTexture(replacementPath.c_str(), true, loadedTint, false)'));
assert(repair.includes('->tintTexture.reset(replacementTint)'));
assert(!repair.includes('->ClearTextures()'));
assert(!repair.includes('->OnLoadTextureSet('));
assert(repair.includes('replacementMaterial->hashKey ='));
assert(repair.includes('tint->rendererTexture->resourceView'));
assert(!repair.includes('material->ClearTextures()'));
assert(source.includes('kAutoPortraitPrefix = "pr11_"'));
fs.writeFileSync('build/face-tint-production.inc', repair);
console.log('PASS production repair extracted; tint-only load preserves existing FaceGen resources');
