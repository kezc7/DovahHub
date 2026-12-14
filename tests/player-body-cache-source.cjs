const fs=require('fs'),assert=require('assert/strict');
const source=require('./lib/source.cjs').readSource('src/main.cpp');
const body=source.slice(source.indexOf('    bool LoadPersonBody('),source.indexOf('    // Keep the copied skeleton'));
assert(body.includes('g_bodyCopies->find(key)'));
assert(body.includes('it->second.reusable') && body.includes('body = it->second.node;'));
assert(body.includes('g_bodyCopies->emplace(key, BodyCopy{ body, reusable, std::move(shared), ++g_bodyCopyClock })'));
// DHUB-228: a copy that can't be reused is replaced in the map and handed to the release queue, which keeps it for the
// session unless FreeBodyCopies is on and the copy's shared storage was recorded when it was made.
assert(body.indexOf('auto shared = DovahHub::RecordSharedStorage(live, node);') > body.indexOf('live->Clone()'), 'shared storage recorded at copy time');
assert(body.indexOf('QueueCopyRelease(std::move(it->second.node), std::move(it->second.shared), a_formId, "a new copy of the same look");') < body.indexOf('it->second = { body, reusable, std::move(shared), ++g_bodyCopyClock };'));
// DHUB-49 fix B: a copy is reused only if neither its skins nor its materials still follow the live actor.
assert(body.includes('const int skinShared = DovahHub::RebindBodySkin(live, node, a_formId);') && body.includes('const bool reusable = skinShared == 0 && fadeShared == 0;'));
// DHUB-39: bounded per person, checked before any copy is made, and the log shows reuse.
assert(body.indexOf('g_previewCopies.Full(a_formId)') < body.indexOf('live->Clone()'));
assert(body.includes('reusing the full-body copy for the same look'));
// DHUB-228: only the least recently used looks beyond kKeptBodyCopies leave the map, never the one being shown (DHUB-230:
// nor the Wardrobe's kept before copy), and only through the release queue; nothing else is erased, cleared or reset here.
assert(/while \(g_bodyCopies->size\(\) > kKeptBodyCopies\) \{[\s\S]{0,500}if \(at->second\.node == body \|\| IsBeforeCopy\(at->second\.node\.get\(\)\)\) continue;[\s\S]{0,200}if \(oldest == g_bodyCopies->end\(\)\) break;\s*QueueCopyRelease\(std::move\(oldest->second\.node\)[^;]*;\s*g_bodyCopies->erase\(oldest\);/.test(body), 'least recently used looks go through the queue');
assert((body.match(/erase|clear\(|reset\(/g) || []).length === 1, 'tab switching evicts nothing else');
assert(body.indexOf('g_bodyCopies->find(key)')<body.indexOf('live->Clone()'));
assert(body.includes('const auto key = PreviewAppearanceFor(actor, live);'));
const head=source.slice(source.indexOf('    RE::NiPointer<RE::NiNode> LoadLivePersonHead('),source.indexOf('    bool PlayerOutfitInventoryBusy();'));
assert(head.includes('const auto key = PreviewAppearanceFor(a_actor, live);'));
assert(head.indexOf('g_previewCopies.Full(a_actor->GetFormID())') < head.indexOf('live->Clone()'));
assert(head.includes('reusing the loaded-head copy for the same look'));
// No scene addresses in the key: a freed address can never match a stale copy.
const keyFn = source.slice(source.indexOf('    DovahHub::PreviewAppearance PreviewAppearanceFor('), source.indexOf('    // Returns how many materials the copy shares'));
assert(keyFn.length > 0 && !/reinterpret_cast<std::uintptr_t>/.test(keyFn), 'preview keys use stable identities only');
assert(!/g_liveHeadCopies->(?:erase|clear)|g_bodyCopies->clear/.test(source),'live heads are kept and the body copies are never cleared');
assert((source.match(/g_bodyCopies->erase/g) || []).length === 1, 'body copies leave the map only in the least-recently-used trim');
console.log('PASS player body cache: appearance-aware body/head reuse, retained skeleton copies across tab and save changes');
