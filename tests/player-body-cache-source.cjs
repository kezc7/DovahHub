const fs=require('fs'),assert=require('assert/strict');
const source=require('./lib/source.cjs').readSource('src/main.cpp');
const body=source.slice(source.indexOf('    bool LoadPersonBody('),source.indexOf('    // Keep the copied skeleton'));
assert(body.includes('g_bodyCopies->find(key)'));
assert(body.includes('it->second.reusable') && body.includes('body = it->second.node;'));
assert(body.includes('g_bodyCopies->emplace(key, BodyCopy{ body, reusable })'));
// A copy that can't be reused is replaced in the map but kept, never freed.
assert(body.indexOf('g_setAsideCopies->push_back(std::move(it->second.node))') < body.indexOf('it->second = { body, reusable };'));
// DHUB-49 fix B: a copy is reused only if neither its skins nor its materials still follow the live actor.
assert(body.includes('const int skinShared = DovahHub::RebindBodySkin(live, node, a_formId);') && body.includes('const bool reusable = skinShared == 0 && fadeShared == 0;'));
// DHUB-39: bounded per person, checked before any copy is made, and the log shows reuse.
assert(body.indexOf('g_previewCopies.Full(a_formId)') < body.indexOf('live->Clone()'));
assert(body.includes('reusing the full-body copy for the same look'));
assert(!/erase|clear\(|reset\(/.test(body),'tab switching must not evict retained skeleton copies');
assert(body.indexOf('g_bodyCopies->find(key)')<body.indexOf('live->Clone()'));
assert(body.includes('const auto key = PreviewAppearanceFor(actor, live);'));
const head=source.slice(source.indexOf('    RE::NiPointer<RE::NiNode> LoadLivePersonHead('),source.indexOf('    bool PlayerOutfitInventoryBusy();'));
assert(head.includes('const auto key = PreviewAppearanceFor(a_actor, live);'));
assert(head.indexOf('g_previewCopies.Full(a_actor->GetFormID())') < head.indexOf('live->Clone()'));
assert(head.includes('reusing the loaded-head copy for the same look'));
// No scene addresses in the key: a freed address can never match a stale copy.
const keyFn = source.slice(source.indexOf('    DovahHub::PreviewAppearance PreviewAppearanceFor('), source.indexOf('    // Returns how many materials the copy shares'));
assert(keyFn.length > 0 && !/reinterpret_cast<std::uintptr_t>/.test(keyFn), 'preview keys use stable identities only');
assert(!/g_(?:bodyCopies|liveHeadCopies)->(?:erase|clear)/.test(source),'retained preview skeletons must never be evicted');
console.log('PASS player body cache: appearance-aware body/head reuse, retained skeleton copies across tab and save changes');
