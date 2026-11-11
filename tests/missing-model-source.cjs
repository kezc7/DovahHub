const fs=require('node:fs'),assert=require('node:assert/strict');
const main=require('./lib/source.cjs').readSource('src/main.cpp');
const creature=fs.readFileSync('src/CreaturePreview.cpp','utf8');
function extract(source,start,end,file){
 const a=source.indexOf(start),b=source.indexOf(end,a);
 assert(a>0 && b>a);fs.writeFileSync('build/'+file,source.slice(a,b));
}
extract(main,'    RE::NiNode* PrivateFaceInCopy(','    RE::NiPointer<RE::NiNode> LoadLivePersonHead(','missing-head-production.inc');
extract(creature,'    std::vector<RE::TESObjectARMO*> CreatureSkins(','    RE::NiPointer<RE::NiNode> LoadCreatureSkin(','creature-skins-production.inc');
extract(creature,'    RE::NiPointer<RE::NiNode> LoadCreaturePreview(','\n}', 'creature-fallback-production.inc');
const load=main.slice(main.indexOf('    void LoadPersonHead('),main.indexOf('    void UpdatePerson('));
assert(load.includes('creature unavailable; trying original FaceGeom'));
assert.equal((load.match(/LoadLivePersonHead\(actor\)/g)||[]).length,2);
assert(load.includes('!liveHead && key ? RepairMissingFaceTint'));
assert(load.includes('g_person.liveHead = liveHead'));
assert(main.includes('const int moved = g_person.liveHead ? 0 : FixRestPose'));
assert(main.includes('PreviewAppearanceFor(a_actor, live)') && !main.includes('g_liveHeadEpoch') && main.includes('key.face.push_back(static_cast<std::int32_t>(morph * 1000.0f))'));
const fallback=main.slice(main.indexOf('    RE::NiPointer<RE::NiNode> LoadLivePersonHead('),main.indexOf('    void LoadPersonHead('));
assert(fallback.indexOf('retained.node =')<fallback.indexOf('PrivateFaceInCopy('));
assert(fallback.includes('FaceSkinIsPrivate(live, node, copiedFace) && KeepOnlyFaceGeometry'));
assert(fallback.indexOf('DovahHub::RebindBodySkin')<fallback.indexOf('FaceSkinIsPrivate'));
assert(!/->(?:Enable|Disable|MoveTo|SetRace|Reset3D|Clone3D|Load3D|SetActorValue)\s*\(/.test(fallback));
assert(!/Harkon|Morven/.test(creature+fallback));
console.log('PASS production missing-model helpers extracted; file/live/race fallbacks, look-keyed copies and read-only guards');
