// Portraits, heads, notes, ranks and the wardrobe live in one shared folder for every save.
const fs=require('node:fs'),assert=require('node:assert/strict');
const main=require('./lib/source.cjs').readSource('src/main.cpp'),page=fs.readFileSync('web/index.html','utf8');
const body=(name)=>{const at=main.indexOf('std::filesystem::path '+name+'()');assert(at>0,name);return main.slice(at,main.indexOf('\n    }',at));};
for(const name of ['GetPortraitDirectory','GetPortraitStore','GetCharacterCardDirectory'])assert(!body(name).includes('CharacterScope'),name+' is not per save');
// Per-save folders left by earlier builds are folded back in once, at data load, before the carry-over.
assert(main.includes('void FoldPerSaveFolders(')&&/FoldPerSaveFolders\(GetPortraitDirectory\(\)\);\s*FoldPerSaveFolders\(GetPortraitStore\(\)\);\s*MigratePortraitFolder\(\);\s*CarryOverPortraits\(\);/.test(main));
assert(main.includes('done += ".merged";')&&main.includes('"wardrobe.json.bak-"'));
assert(!main.includes('legacy portrait data left unassigned'));
// The manual studio makes everyone missing, not a capped batch.
assert(page.includes('queue: queue, index: 0'));
console.log('PASS shared portraits: one folder for every save, per-save folders folded back once, uncapped studio');
