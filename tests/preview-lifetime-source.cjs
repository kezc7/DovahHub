// DHUB-77: which preview copies may be let go, and how, as main.cpp wires PreviewLifetime.h. Copies of live 3D are
// never freed; copies built from records go through the cache, only when the build found nothing shared with the model
// database, from a timer on the game thread, while the cache is the copy's last holder. The header only appends.
const fs = require('node:fs'), assert = require('node:assert/strict');
const read = (f) => require('./lib/source.cjs').readSource(f).replace(/\r\n/g, '\n');
const main = read('src/main.cpp'), life = read('src/PreviewLifetime.h'), creature = read('src/CreaturePreview.cpp');
const header = read('src/api/DovahHub_API.h'), previews = read('src/ModulePreviews.h'), checks = read('src/SelfTestChecks.cpp');

// The reason is written down where the rules are.
for (const words of ['crash-2026-11-03-02-32-54.log', 'scalable_aligned_free', 'boneWorldTransforms', 'double free', 'A > B > A']) {
  assert(life.includes(words), 'PreviewLifetime.h says why: ' + words);
}

// Live copies: live heads and set-aside copies are kept for the session. DHUB-228: a body copy may be let go, but only
// from the release queue, with FreeBodyCopies on, on the game thread, after the delay, while the queue is its last holder,
// and after the storage it shares with the live actor was cleared in it.
assert(!/g_bodyCopies->clear|g_liveHeadCopies->erase|g_liveHeadCopies->clear|g_setAsideCopies->clear/.test(main), 'live heads and set-aside copies are never freed');
assert(/if \(!g_freeBodyCopiesSetting\.load\(\) \|\| !a_shared\.recorded\) \{\s*g_setAsideCopies->push_back\(std::move\(a_node\)\);/.test(main), 'kept for the session unless freeing is on and the shared storage is known');
assert(/now - it->queuedMs < static_cast<double>\(DovahHub::PreviewLifetime::kReleaseDelayMs\)/.test(main), 'after the delay');
assert(/it->node->GetRefCount\(\) != 1/.test(main), 'only while the queue is the last holder');
assert(main.indexOf('DovahHub::ForgetSharedStorage(it->node.get(), it->shared);') < main.indexOf('it->node.reset();'), 'shared storage cleared before the copy goes');

// Record copies: one cache, private only, released from a timer while the cache is the last holder.
assert(main.includes('DovahHub::PreviewLifetime::Cache<RE::NiPointer<RE::NiNode>>* g_moduleRecordCopies'));
assert(main.includes('copy = DovahHub::LoadCreatureFromRecords(records.race, a_entry.spec.sex == 1, records.skin, records.armor, logId, &sharedLinks);'));
// DHUB-177: with the time, so a replaced copy is queued (or kept) rather than dropped while it may still be drawn.
assert(main.includes('g_moduleRecordCopies->Put(key, a_entry.module, copy, sharedLinks == 0, SteadyMs());'), 'only a copy that shares nothing may be freed');
assert(/links \+= sourceSkins\.contains\(skin\) \? 1 : 0;\s*links \+= skin->bones && sourceSkins\.contains\(skin->bones\) \? 1 : 0;\s*links \+= skin->boneWorldTransforms && sourceSkins\.contains\(skin->boneWorldTransforms\) \? 1 : 0;/.test(creature),
  'the build counts shared skin instances and both skin arrays');
assert(main.includes('g_moduleRecordCopies->Drain(SteadyMs(), [](const RE::NiPointer<RE::NiNode>& a_copy) { return a_copy ? a_copy->GetRefCount() : 1u; });'),
  'let go only while the cache holds the last reference');
assert(/void ScheduleRecordCopyDrain\(\)\s*\{[\s\S]{0,200}DovahHub::GameThread::After\(std::chrono::milliseconds\(DovahHub::PreviewLifetime::kReleaseDelayMs \+ 100\), \[\]\(\) \{ DrainRecordCopies\(\); \}\);/.test(main),
  'from a timer on the game thread, after the delay');
assert(life.includes('if (a_now - it->since >= kReleaseDelayMs && a_holders(it->copy) == 1) {'));
assert(life.includes('if (!it->second.privateCopy || a_inUse(key)) continue;'), 'a shared or used copy is never queued');
// Trimmed when a handle is released, on load and when DovahHub closes.
assert(main.includes('if (fromRecords) TrimRecordCopies(module);'));
assert((main.match(/TrimRecordCopies\(\{\}\);/g) || []).length === 2, 'on load and on close');
assert(previews.includes('bool UsesLook(const std::string& a_module, const std::string& a_key) const'));
assert(!previews.includes('return Added::FileLimit;'), 'no looks limit any more');

// The header: appended, never changed. The old limits' text stays; a note and a constant come after.
assert(header.includes('kHostWithFreedPreviews = 9802;') && /inline bool HasFreedPreviews\(const DovahHubApi1\* api\)/.test(header));
assert(header.includes('at most 48 different looks built from records ("base"); the same look again reuses its copy.'), 'the 0.97.7 text is untouched');
const table = header.slice(header.indexOf('struct DovahHubApi1'), header.indexOf('    };', header.indexOf('struct DovahHubApi1')));
assert(table.indexOf('// ---- from 0.98.2: check HasFreedPreviews(api)') > table.indexOf('(*FinishSelfTest)('), 'the note comes after the last call');

// The self-test cycles looks and checks the cache afterwards.
assert(checks.includes('Step("preview.cycle"') && checks.includes('stats.held <= DovahHub::PreviewLifetime::kKeptPerModule && stats.queued == 0 && released > 0'));
console.log('PASS preview lifetimes wired: live copies kept, record copies freed only when private, unused, after the delay and as last holder; header appended; self-test cycles');
