// DHUB-49 fix B, narrowed by DHUB-66: a copy isn't reused when a skin's root is left on the live actor or
// points anywhere outside both trees, or when a shared material is faded by a node outside the copy. A root
// Clone() already moved into the copy is the normal case (custom followers, the player) and doesn't count.
const fs = require('node:fs'), assert = require('node:assert/strict');
const skin = fs.readFileSync('src/BodySkin.cpp', 'utf8'), main = require('./lib/source.cjs').readSource('src/main.cpp');
assert(skin.includes('copyObjects.insert(a_object);') && skin.includes('liveObjects.insert(a_object);'), 'both trees are known');
assert(/\} else if \(!skin->rootParent \|\| copyObjects\.contains\(skin->rootParent\)\) \{\s*\+\+ownRoots;\s*\} else if \(liveObjects\.contains\(skin->rootParent\)\) \{\s*\+\+liveRoots;\s*\} else \{\s*\+\+otherRoots;/.test(skin), 'roots sorted by where they point');
// A root already in the copy is safe (ownRoots isn't counted); since the 25 Nov API review (L7), a bone or transform
// still on the live actor after the remap counts too.
assert(skin.includes('return shared + liveRoots + otherRoots + liveLeft;'), 'a root already in the copy is safe');
assert(skin.includes('skin roots: {} in the copy, {} on the live actor, {} elsewhere'), 'all three counts logged');
const fades = main.slice(main.indexOf('    int RepointBodyFades('), main.indexOf('    // Which hair the full body carries'));
assert(fades.includes('sharedOutside += isShared ? 1 : 0;') && fades.includes('return sharedOutside;') && fades.includes('{} shared and left'), 'a shared outside-faded material counts and is logged');
assert(main.includes('const bool reusable = skinShared == 0 && fadeShared == 0;'));
assert(/const int fadeShared = RepointBodyFades\(live, node, a_actor->GetFormID\(\)\);\s*const bool sharesSkin = skinShared != 0 \|\| fadeShared != 0;/.test(main));
console.log('PASS body sharing: roots on the live actor or elsewhere and outside-faded shared materials keep a copy from reuse; roots in the copy are fine');
