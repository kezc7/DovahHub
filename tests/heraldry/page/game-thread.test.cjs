// THREADS and the pump (PUMP-RULE): neither of SKSE's task queues reaches the game's main thread in every load order,
// so game work goes to the suite's pump (third_party/dovah-api/DovahGameThread.h, copied unchanged from DovahHub),
// installed at kPostLoad. Nothing here queues game work on SKSE's task queues, every hand-off names its place, and each
// place that touches the game warns once in the log if it ever runs off the game thread.
//   node --test tests/page/game-thread.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const ROOT = path.resolve(__dirname, '../..');
const PLUGIN = path.join(ROOT, 'src/plugin');
const read = (name) => fs.readFileSync(path.join(PLUGIN, name), 'utf8');
const SHARED = path.join(ROOT, 'third_party/dovah-api/DovahGameThread.h');
const HUB_COPY = path.resolve(ROOT, '../DovahHub/src/api/DovahGameThread.h');

test('no SKSE task queue for game work: the pump does it, installed at kPostLoad', () => {
  for (const name of fs.readdirSync(PLUGIN).filter((n) => /\.(cpp|h)$/.test(n))) {
    const text = read(name).replace(/\/\/[^\n]*/g, '');
    assert.ok(!/AddTask\s*\(|AddUITask\s*\(/.test(text), `${name} still queues on SKSE's task queues`);
  }
  const gt = read('GameThread.h');
  assert.ok(gt.includes('#include "dovah-api/DovahGameThread.h"'), 'the shared header');
  assert.ok(gt.includes('DovahGameThread::Install("DovahHeraldry")'));
  assert.ok(gt.includes('DovahGameThread::Run(a_where, std::move(a_work))') && gt.includes('DovahGameThread::Post(a_where, std::move(a_work))') &&
    gt.includes('DovahGameThread::Note(a_where)'), 'Run, Defer and Note are the pump\'s');
  assert.ok(!/std::thread|sleep_for|RE::Main/.test(gt.replace(/\/\/[^\n]*/g, '')), 'no re-post thread and no RE::Main thread check of our own');
  const main = read('main.cpp');
  assert.ok(/kPostLoad\) dovah::GameThread::Install\(\);/.test(main), 'installed at kPostLoad');
  assert.ok(!main.includes('AtLoad') && !main.includes('LogOnce'));
});

test('the shared header is DovahHub\'s, unchanged', () => {
  const ours = fs.readFileSync(SHARED);
  assert.ok(ours.toString().includes('namespace DovahGameThread') && ours.toString().includes('inline void Install(const char* a_name, bool a_host = false)'));
  // the same text as DovahHub's copy at the commit it was taken from (third_party/dovah-api/SOURCE: the shared headers
  // come from a named DovahHub commit, never its working copy or its latest, which moves on). A checkout may give
  // either copy CRLF line endings. Skipped where DovahHub's repository isn't beside this one.
  const text = (b) => b.toString().replace(/\r\n/g, '\n');
  const source = fs.readFileSync(path.join(path.dirname(SHARED), 'SOURCE'), 'utf8');
  // every shared header, each at the commit SOURCE names (DovahHub_API.h 1d05a4f, DHUB-110's Family page gallery, and DovahGameThread.h 025314d (DHUB-123) as
  // TEAM-RULES names them; DHR-20's sibling deeds add DovahStable's and DovahWorks' API headers from their own repositories)
  for (const header of ['DovahGameThread.h', 'DovahHub_API.h', 'DovahStable_API.h', 'DovahWorks_API.h']) {
    const found = source.match(new RegExp(`^${header.replace('.', '\\.')}\\s+([0-9a-f]{7,40})\\b(?:[ \\t]+(\\w+))?`, 'm')) || [];
    const commit = found[1];
    const repo = path.resolve(ROOT, '..', found[2] || 'DovahHub');
    assert.ok(commit, `SOURCE names no commit for ${header}`);
    let committed = null;
    try {
      committed = require('node:child_process').execFileSync('git', ['-C', repo, 'show', `${commit}:src/api/${header}`], { stdio: ['ignore', 'pipe', 'ignore'] });
    } catch {
      committed = null;
    }
    const copy = fs.readFileSync(path.join(path.dirname(SHARED), header));
    if (committed) assert.equal(text(copy), text(committed), `third_party/dovah-api/${header} differs from DovahHub's at ${commit}`);
  }
});

test('every hand-off names its place, and every place that touches the game warns off the game thread', () => {
  const handOffs = {
    'Worn.cpp': ['dressing what an actor wears', 'dressing a shield on the ground'],
    'HomeBanners.cpp': ['dressing a home banner', 'a home\'s banner', 'resetting home banners'],
    'StandingBanners.cpp': ['confirming a standing banner\'s placement', 'setting up a standing banner', 'moving a packed banner', 'resetting standing banners', 'a follower setting up a standing banner', 'taking down a standing banner', 'dressing a standing banner'],
    'Textures.cpp': ['announcing a new texture'],
    'Stones.cpp': ['the standing stone check'],
    'Grants.cpp': ['the dragon soul grant', 'the Sovngarde check', 'the thane check', 'the guild office check', 'the sibling deeds check'],
    'HeraldSettings.cpp': ['naming the items'],
    'Family.cpp': ['reading the family'],
  };
  for (const [name, places] of Object.entries(handOffs)) {
    const text = read(name);
    for (const place of places) assert.ok(new RegExp(`GameThread::(Defer|DeferInThisSave|Run|After)\\("${place}"`).test(text), `${name}: no hand-off named ${place}`);
    assert.ok(!/GameThread::(Defer|DeferInThisSave|Run|After)\(\[/.test(text), `${name}: a hand-off without a name`);
  }
  const notes = {
    'Worn.cpp': ['dressing what an actor wears', 'dressing a shield on the ground'],
    'HomeBanners.cpp': ['dressing a home banner'],
    'StandingBanners.cpp': ['dressing a standing banner', 'a follower setting up a standing banner', 'setting up a standing banner', 'taking down a standing banner'],
    'Textures.cpp': ['announcing a new texture'],
    'Herald.cpp': ['a DovahHub request', 'SetHorseArms (API)'],
    'Stones.cpp': ['the standing stone check'],
    'Grants.cpp': ['the dragon soul check', 'the Sovngarde check', 'the thane check', 'the guild office check', 'the sibling deeds check'],
    'HeraldSettings.cpp': ['naming the items'],
    'Family.cpp': ['reading the family'],
  };
  for (const [name, places] of Object.entries(notes)) {
    const text = read(name);
    for (const place of places) assert.ok(text.includes(`GameThread::Note("${place}")`), `${name}: no warning for ${place}`);
  }
});

test('only accepting the current native placement prompt creates a player banner', () => {
  const banners = read('StandingBanners.cpp');
  const answer = banners.slice(banners.indexOf('class PlacementAnswer'), banners.indexOf('void AskToPlace'));
  assert.match(answer, /if \(ticket != g_placementTicket\) return;/);
  assert.match(answer, /CancelPlacement\(\);[\s\S]+if \(a_answer != Message::kUnk0 \|\| !Loose\(packed.get\(\)\)\) return;/);
  assert.match(answer, /SetUpWhereItLies\(packed.get\(\), player, position\);/);
  assert.equal((banners.match(/\bSetUpWhereItLies\(/g) || []).length, 2, 'call site and definition');
  assert.match(banners, /buttonText.push_back\(Translate\("Place here"[^\n]+\n[^\n]+buttonText.push_back\(Translate\("Keep moving"/);
  assert.match(read('CoSave.cpp'), /void OnRevert[\s\S]+StandingBanners::Reset\(\);/);
});

test('placing uses the settled bundle and requires ground before consuming it', () => {
  const banners = read('StandingBanners.cpp');
  const wait = banners.slice(banners.indexOf('void WaitForPlacement'), banners.lastIndexOf('void QueuePlacement'));
  assert.match(wait, /model \? model->world.translate : packed->GetPosition\(\)/);
  assert.match(wait, /if \(!model \|\| velocity.SqrLength\(\) > 4.0f \|\| player->GetGrabbedRef\(\)/);
  assert.match(wait, /AskToPlace\(a_ticket, position\);/);
  const place = banners.slice(banners.indexOf('void SetUpWhereItLies'), banners.indexOf('class PlacementAnswer'));
  assert.match(place, /if \(!ground\) \{[\s\S]+return;\s+\}\s+a_position.z = \*ground;/);
  assert.match(place, /a_position.z = \*ground;[\s\S]+CreateReferenceAtLocation\(Get\(\).standing, a_position,[\s\S]+if \(!ref\) \{[^}]+return;[^}]+\}\s+Remove\(a_packed\);/);
  const loaded = banners.slice(banners.indexOf('ProcessEvent(const RE::TESObjectLoadedEvent'), banners.indexOf('ProcessEvent(const RE::TESGrabReleaseEvent'));
  assert.doesNotMatch(loaded, /QueuePlacement/);
  assert.match(banners, /if \(grabbed\) CancelPlacement\(\);\s+else QueuePlacement\(ref->CreateRefHandle\(\), kAfterDrag\);/);
});

// DHR-86: a menu doesn't run the prompt's clock out, and a bundle that moved is asked about again
test('time in a menu doesn\'t count towards the placement deadline; a moved bundle asks again', () => {
  const banners = read('StandingBanners.cpp');
  const wait = banners.slice(banners.indexOf('void WaitForPlacement'), banners.lastIndexOf('void QueuePlacement'));
  const menu = wait.indexOf('if (InMenu(ui))'), deadline = wait.indexOf('if (now >= a_deadline)');
  assert.ok(menu > 0 && deadline > menu, 'the menu is looked at before the deadline');
  assert.match(wait, /if \(InMenu\(ui\)\) \{\s+const auto away = now - a_last;\s+WaitForPlacement\(a_ticket, a_due \+ away, a_deadline \+ away, now\);/);
  const answer = banners.slice(banners.indexOf('class PlacementAnswer'), banners.indexOf('void AskToPlace'));
  assert.match(answer, /> 4.0f\) \{[\s\S]+QueuePlacement\(packed->CreateRefHandle\(\), kAfterDrag\);\s+return;\s+\}/);
});

// DHR-83: the 3D-loaded and cell-loaded events can come on a loading thread: what they change is changed on the pump
test('the banners\' lists and the home visit are the game thread\'s, and a change of save forgets them', () => {
  const banners = read('StandingBanners.cpp');
  const loaded = banners.slice(banners.indexOf('ProcessEvent(const RE::TESObjectLoadedEvent'), banners.indexOf('ProcessEvent(const RE::TESGrabReleaseEvent'));
  assert.ok(loaded.includes('GameThread::Defer("dressing a standing banner"'));
  assert.doesNotMatch(loaded.slice(0, loaded.indexOf('GameThread::Defer(')), /g_loaded/, 'no change to the loaded list before the hand-off');
  assert.match(loaded, /GameThread::Defer\("dressing a standing banner"[\s\S]+std::erase\(g_loaded, handle\);[\s\S]+g_loaded.push_back\(handle\);/);
  const reset = banners.slice(banners.indexOf('void Reset()'));
  assert.match(reset, /GameThread::Run\("resetting standing banners", \[\] \{\s+CancelPlacement\(\);\s+g_loaded.clear\(\);\s+g_loading.clear\(\);/);
  const homes = read('HomeBanners.cpp');
  const cell = homes.slice(homes.indexOf('ProcessEvent(const RE::TESCellFullyLoadedEvent'), homes.indexOf('ProcessEvent(const RE::TESObjectLoadedEvent'));
  assert.doesNotMatch(cell.slice(0, cell.indexOf('GameThread::Defer(')), /Visit\(/, 'no visit in the event itself');
  assert.match(cell, /GameThread::Defer\("a home's banner"[\s\S]+cell->GetFormID\(\) == id\) Visit\(cell\);/);
  assert.match(homes, /void Reset\(\) \{ GameThread::Run\("resetting home banners", \[\] \{ g_waiting.clear\(\); \}\); \}/);
  assert.match(read('CoSave.cpp'), /void OnRevert[\s\S]+StandingBanners::Reset\(\);\s+HomeBanners::Reset\(\);/);
});

// DHR-94: no thread of ours sleeps before handing work over: the pump waits, from GameThread::After
test('delays wait on the pump, and what is earned is read on the game thread', () => {
  const gt = read('GameThread.h');
  assert.match(gt, /inline void After\(const char\* a_where, std::chrono::milliseconds a_delay, std::function<void\(\)> a_work, Saves a_saves = Saves::ThisOne\)/);
  assert.match(gt, /DovahGameThread::Post\(a_at, \[a_at, a_due, a_save, a_any, a_do\] \{\s+if \(!a_any && a_save != Save\(\)\) return;[^\n]*\s+if \(std::chrono::steady_clock::now\(\) < a_due\) Next\(a_at, a_due, a_save, a_any, a_do\);\s+else a_do\(\);/);
  for (const name of fs.readdirSync(PLUGIN).filter((n) => /\.(cpp|h)$/.test(n))) {
    const text = read(name).replace(/\/\/[^\n]*/g, '');
    assert.ok(!/sleep_for/.test(text), `${name} still sleeps`);
    // the two workers that stay: the texture drawing and the reading of the charge packs, neither touching the game
    if (!['Textures.cpp', 'Packs.cpp'].includes(name)) assert.ok(!/std::thread\(/.test(text), `${name} starts a thread`);
  }
  const grants = read('Grants.cpp');
  const place = grants.slice(grants.indexOf('struct PlaceSink'), grants.indexOf('PlaceSink g_placeSink'));
  assert.doesNotMatch(place.slice(0, place.indexOf('GameThread::Defer(')), /g_earned|ThanesLeft\(\)|OfficesLeft\(\)/, 'nothing earned read in the event');
  for (const handler of ['void OnStableMessage', 'void OnWorksMessage']) {
    const body = grants.slice(grants.indexOf(handler), grants.indexOf('}', grants.indexOf(handler)) + 1);
    assert.doesNotMatch(body.slice(0, body.indexOf('GameThread::Defer(')), /g_earned/, `${handler}: nothing earned read where the message came`);
  }
  const stage = grants.slice(grants.indexOf('struct StageSink'), grants.indexOf('StageSink g_stageSink'));
  assert.doesNotMatch(stage.slice(0, stage.indexOf('GameThread::After(')), /ThanesLeft\(\)|OfficesLeft\(\)/);
  assert.match(read('Worn.cpp'), /"actor":"\{\}","path":"\{\}"\}\}\)", a_horse->GetFormID\(\), JsonEscape\(a_key\), path\)/);
});

// DHR-95: a delay from one save is dropped once another is loaded, except the session's own notice; the stone check
// still lets go of its burst
test('delays from the save before are dropped', () => {
  const gt = read('GameThread.h');
  assert.match(gt, /inline void\s+NewSave\(\) \{ \+\+g_save; \}/);
  assert.match(read('CoSave.cpp'), /void OnRevert\(SKSE::SerializationInterface\*\)\s+\{\s+GameThread::NewSave\(\);/);
  assert.match(read('Herald.cpp'), /"the DovahHub notice"[\s\S]+?\}, GameThread::Saves::Any\);/);
  const stones = read('Stones.cpp');
  assert.match(stones, /save = GameThread::Save\(\)\] \{\s+if \(save == GameThread::Save\(\)\) CheckStone\(\);\s+if \(last\) pending = false;\s+\}, GameThread::Saves::Any\);/);
  for (const name of fs.readdirSync(PLUGIN).filter((n) => /\.cpp$/.test(n)))
    for (const m of read(name).matchAll(/GameThread::Saves::Any/g)) assert.ok(['Herald.cpp', 'Stones.cpp'].includes(name), `${name}: a delay kept across saves`);
});
