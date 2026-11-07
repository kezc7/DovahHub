// DHUB-49 fix B: a skin root outside the copy and a shared material faded by a node outside the copy both
// count as sharing, so such a copy is never reused after the live 3D reloads; both counts are logged.
const fs = require('node:fs'), assert = require('node:assert/strict');
const skin = fs.readFileSync('src/BodySkin.cpp', 'utf8'), main = fs.readFileSync('src/main.cpp', 'utf8');
assert(/\} else if \(skin->rootParent\) \{[\s\S]{0,160}\+\+unmatchedRoots;/.test(skin) && skin.includes('return shared + unmatchedRoots;'), 'an unmatched root counts');
assert(skin.includes('{} skin root(s) outside the copy'), 'and is logged');
const fades = main.slice(main.indexOf('    int RepointBodyFades('), main.indexOf('    // Which hair the full body carries'));
assert(fades.includes('sharedOutside += isShared ? 1 : 0;') && fades.includes('return sharedOutside;') && fades.includes('{} shared and left'), 'a shared outside-faded material counts and is logged');
// Both copy kinds use both counts, and the fades are always repointed.
assert(main.includes('const bool reusable = skinShared == 0 && fadeShared == 0;'));
assert(/const int fadeShared = RepointBodyFades\(live, node, a_actor->GetFormID\(\)\);\s*const bool sharesSkin = skinShared != 0 \|\| fadeShared != 0;/.test(main));
console.log('PASS body sharing: unmatched skin roots and outside-faded shared materials keep a copy from being reused');
