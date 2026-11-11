const fs=require('node:fs'),assert=require('node:assert/strict');
const main=require('./lib/source.cjs').readSource('src/main.cpp');
const html=fs.readFileSync('web/index.html','utf8');
const family=fs.readFileSync('web/family.js','utf8');
const native=fs.readFileSync('src/Family.cpp','utf8');
const live=main.slice(main.indexOf('    RE::NiPointer<RE::NiNode> LoadLivePersonHead('),main.indexOf('    void LoadPersonHead('));
assert(!live.includes('IsPlayerRef()'));
assert(live.includes('Get3D(false)') && live.includes('GetFaceNodeSkinned()'));
assert(live.includes('FaceSkinIsPrivate(live, node, copiedFace) && KeepOnlyFaceGeometry'));
// The key is the look itself (face sliders included), so another save's player only matches the same look.
assert(live.includes('PreviewAppearanceFor(a_actor, live)') && !main.includes('g_liveHeadEpoch') && main.includes('key.face.push_back(static_cast<std::int32_t>(morph * 1000.0f))'));
const key=main.slice(main.indexOf('    std::optional<FaceGenKey> FaceGenKeyFor('),main.indexOf('    std::string FaceGeomPath('));
assert(key.includes('a_actor->IsPlayerRef()')); // player is never an exported NPC or shared portrait PNG
const head=main.slice(main.indexOf('    void LoadPersonHead('),main.indexOf('    void UpdatePerson('));
assert(head.indexOf('PlayerOutfitInventoryBusy()')<head.indexOf('LoadLivePersonHead(actor)'));
assert(native.includes('{"refId",available ? player->GetFormID() : 0}'));
assert(family.includes("playerFace.id = 'family-player-portrait'"));
assert(family.includes('window.dovahhubShowFamilyPlayer(snapshot.available ? snapshot.player : null, snapshot.epoch, !!refreshPlayer)'));
const show=html.slice(html.indexOf('    window.dovahhubShowFamilyPlayer ='),html.indexOf('    function showTryOnPortrait('));
assert(show.includes('familyRoutePanel.hidden') && show.includes("mode: 'head'"));
assert(show.includes('epoch +') && show.includes('peopleGeneration += 1'));
assert(!show.includes('SavePersonPortrait'));
assert(html.includes("if (route !== 'family' && peopleSurfaceOwner === 'family') stopLivePortrait()"));
assert(html.includes("familyTreePanel.addEventListener('scroll', syncFamilyPlayerRect"));
console.log('PASS Family player reference, live third-person head/private-copy guard, look-keyed copies, shared-surface lifecycle and no shared portrait file');
