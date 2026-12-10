// The plugin's code that only the game runs, checked by its text: the texture worker's files (DHR-84).
//   node --test tests/page/plugin-safety.test.cjs
const test = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const ROOT = path.resolve(__dirname, '../../..');
const read = (name) => fs.readFileSync(path.join(ROOT, 'src/features/heraldry', name), 'utf8');
const between = (text, from, to) => text.slice(text.indexOf(from), to ? text.indexOf(to, text.indexOf(from)) : undefined);

test('DHR-84: a cleanup keeps the file being written, and a failed drawing is drawn again', () => {
  const textures = read('Textures.cpp');
  assert.match(between(textures, 'void Cleanup()', 'void Announce'), /keep.insert\(keep.end\(\), \{ slot.current, slot.wanted, slot.wanted \+ "\.tmp" \}\)/);
  const failed = between(textures, 'void Failed(', 'void Draw(');
  assert.match(failed, /it->second.wanted == a_name\) it->second.wanted = it->second.current;/);
  const draw = between(textures, 'void Draw(', 'void Work()');
  assert.equal((draw.match(/Failed\(a_key, a_job.name\);\s+return;/g) || []).length, 2, 'both the drawing and the write give it up');
  const write = between(textures, 'bool WriteFile(', 'void Cleanup()');
  assert.match(write, /if \(!ec\) return true;[\s\S]+std::filesystem::remove\(tmp, left\);[\s\S]+return false;/);
});

test('DHR-85: the API\'s calls for any thread read no game and no unlocked settings', () => {
  const api = read('Api.cpp').replace(/\/\/[^\n]*/g, '');
  const arms = between(api, 'std::optional<Arms> ApiArms', 'const DOVAHHERALDRY_API::DovahHeraldryApi1* Table()');
  assert.doesNotMatch(arms, /FollowerArms|MemberArms|Context\(\)|RE::/, 'the arms from the store and the game thread\'s copies only');
  assert.match(arms, /Differenced\(\*mine, d\)/);
  assert.doesNotMatch(api, /g_settings/, 'the finish from g_apiFinish');
  assert.equal((api.match(/g_apiFinish.load\(\)/g) || []).length, 4);
  const settings = read('HeraldSettings.cpp');
  assert.equal((settings.match(/g_apiFinish = g_settings.finish;/g) || []).length, 2, 'set when the settings are read and when saved');
});

test('DHR-90: the family replies to DovahHub cut their text on a character boundary', () => {
  const requests = fs.readFileSync(path.join(ROOT, 'src/features/heraldry/core/heraldry/Requests.cpp'), 'utf8');
  for (const [from, to] of [['Value FamilySection(', 'Value GallerySection('], ['Value GallerySection(', 'Value SectionAction(']]) {
    const body = between(requests, from, to);
    assert.doesNotMatch(body, /\.substr\(0, \d+\)/, `${from} cuts bytes`);
    assert.match(body, /Utf8Prefix\(/);
  }
});

test('DHR-93: the home stand and a follower\'s banner look for walls and ground before they are placed', () => {
  const ground = read('Ground.cpp');
  assert.match(ground, /skip = hit && \(hit == a_skip \|\| hit->Is\(RE::FormType::ActorCharacter\)\);/, 'someone standing there is passed through');
  assert.match(ground, /RE::BSReadLockGuard lock\(world->worldLock\);/);
  const homes = read('HomeBanners.cpp');
  const spot = between(homes, 'RE::NiPoint3 StandSpot(', 'RE::NiPointer<RE::TESObjectREFR> SpawnStand(');
  assert.match(spot, /\{ kInto, kAside \}, \{ kInto, -kAside \}, \{ 120.0f, 0.0f \}, \{ 80.0f, 0.0f \}/);
  assert.match(spot, /if \(Ground::FirstHit\(a_cell, a_arrival \+ up, at \+ way \* kRoom \+ up\)\) continue;/);
  assert.match(spot, /if \(!floor \|\| std::abs\(\*floor - a_arrival.z\) > kStep\) continue;/);
  assert.match(between(homes, 'RE::NiPointer<RE::TESObjectREFR> PlaceStand(', 'void Remove('), /a_at = StandSpot\(a_cell, arrival->first, forward, right, a_checked\);/);
  const banners = read('StandingBanners.cpp');
  const give = between(banners, 'void GiveTo(', 'bool InParty(');
  const probe = give.indexOf('Ground::Below(cell, at, 48.0f, 96.0f, follower.get())'), placed = give.indexOf('PlaceObjectAtMe(');
  assert.ok(probe > 0 && placed > probe, 'the ground is looked for before the banner exists, so it never meets itself');
  // DHR-96: the packed banner's own probe is the shared one, with its old reach
  const below = between(banners, 'std::optional<float> GroundBelow(', 'void SetUpWhereItLies(');
  assert.match(below, /return Ground::Below\(a_packed->GetParentCell\(\), a_at, 16.0f, 64.0f, a_packed\);/);
  assert.doesNotMatch(banners, /PickObject\(/, 'no ray of its own left in StandingBanners');
});

test('DHR-104: the automatic home stand can be packed once, preserving old saves and player-placed banners', () => {
  const homes = read('HomeBanners.cpp');
  assert.match(homes, /bool MovableStands\(\) \{ return true; \}/, 'on: the player approved the preview (26 Nov)');
  assert.match(between(homes, 'SpawnStand(', 'PlaceStand('), /MovableStands\(\) \? static_cast<RE::TESBoundObject\*>\(StandBase\(\)\) : LegacyStand\(\)/);
  assert.match(between(homes, 'bool MarkStandPacked(', 'WritePackedStands()'), /if \(g_packedStands\.contains\(a_cell->GetFormID\(\)\)\) return true;/, 'a cell kept already lets the take-down through');
  assert.match(homes, /LookupForm<RE::TESObjectSTAT>\(kLegacyStand, kPlugin\)/);
  assert.match(homes, /LookupForm<RE::TESObjectACTI>\(kStand, kPlugin\)/);
  const visit = between(homes, 'RE::TESObjectREFR* VisitOther(', 'void Visit(');
  assert.match(visit, /g_packedStands\.contains\(a_cell->GetFormID\(\)\)[\s\S]+return nullptr;[\s\S]+else if \(MovableStands\(\) && legacy != ours\.end\(\)\)[\s\S]+ref = SpawnStand\(a_cell, old->GetPosition\(\), old->GetAngle\(\)\);\s+if \(!ref\) \{[\s\S]+return nullptr;[\s\S]+Remove\(previous\);/);
  const ours = between(homes, 'bool Ours(', 'bool PlayerHouse(');
  assert.match(ours, /base == Base\(\) \|\| base == WallBase\(\) \|\| base == StandBase\(\) \|\| base == LegacyStand\(\)/);
  const banners = read('StandingBanners.cpp');
  const takeDown = between(banners, 'void TakeDown(', 'struct Sink');
  assert.match(takeDown, /if \(\(takenBase == HomeBanners::StandBase\(\) \|\| takenBase == HomeBanners::WallBase\(\)\) && !HomeBanners::MarkStandPacked\(banner->GetParentCell\(\)\)\) return;[\s\S]+AddObjectToContainer\(Get\(\).packed, nullptr, 1, nullptr\);/);
  const save = read('CoSave.cpp');
  assert.match(save, /OpenRecord\(kPackedStandsRecord, homes::kPackedStandsVersion\)/);
  // DHUB-215: SKSE reverts before every load (DovahHub's Revert reaches Herald::Revert), so the list starts empty; a
  // record that fails to read clears what was read with it
  assert.match(save, /void ClearLoaded\(\)[\s\S]+HomeBanners::ClearPackedStands\(\);[\s\S]+void ReadRecord[\s\S]+HomeBanners::ReadPackedStands\(/);
  assert.match(save, /void Revert\(bool a_world\)[\s\S]+HomeBanners::ClearPackedStands\(\);/);
});

test('DHR-107: the wall banner in a home is made on its spot, put back when off it, checked for its wall, and can be taken down', () => {
  const homes = read('HomeBanners.cpp');
  assert.match(homes, /LookupForm<RE::TESObjectACTI>\(kWallBanner, kPlugin\)/);
  const place = between(homes, 'RE::NiPointer<RE::TESObjectREFR> Place(', 'bool OnSpot(');
  assert.match(place, /CreateReferenceAtLocation\(base, at, angle, a_cell,/, 'made where it hangs, with its angle');
  assert.doesNotMatch(place, /PlaceObjectAtMe|data\.angle/, 'not placed at the player and turned afterwards');
  const visit = between(homes, 'void Visit(', 'struct Sink final');
  assert.match(visit, /g_packedStands\.contains\(a_cell->GetFormID\(\)\)\) \{\s+for \(auto\* ref : ours\) Remove\(ref\);[\s\S]+return;/, 'a home whose banner was taken down stays bare');
  assert.match(visit, /if \(!WallBehind\(a_cell, \*spot,[\s\S]+if \(!VisitOther\(a_cell\)\)[^\n]*\n\s+return;/, 'no wall: a stand by the way in');
  assert.match(visit, /else if \(!OnSpot\(ref\.get\(\), \*spot\)\) \{[\s\S]+auto       again = Place\(a_cell, \*spot\);[\s\S]+ref = std::move\(again\);/, 'an existing banner off its spot is hung again on it');
  assert.match(visit, /if \(previous != ref\.get\(\)\) Remove\(previous\);/, 'the old static goes only once the new one hangs');
  const banners = read('StandingBanners.cpp');
  assert.ok((banners.match(/HomeBanners::WallBase\(\)/g) || []).length >= 3, 'the prompt, the sink and the take-down know it');
  const settings = read('HeraldSettings.cpp');
  assert.match(settings, /\{ 0x812, "Banner" \}/);
});

test('DHR-114: standing banners set up in an earlier session are found and dressed after a load and when their cell loads', () => {
  const banners = read('StandingBanners.cpp');
  const dressIn = between(banners, 'int DressIn(', 'void DressLoaded(');
  assert.match(dressIn, /a_ref->GetBaseObject\(\) != Get\(\)\.standing \|\| a_ref->IsDisabled\(\) \|\| a_ref->IsDeleted\(\)/);
  assert.match(dressIn, /logger::info\("standing banners: \{:08X\}: found at[\s\S]+DressAndLog\(a_ref\);/, 'each banner found is logged and dressed');
  const loaded = between(banners, 'void DressLoaded(', 'void GiveTo(');
  assert.match(loaded, /tes->interiorCell[\s\S]+tes->gridCells[\s\S]+cell->IsAttached\(\)/, 'the loaded cells walked as DHR-52 walks them');
  assert.doesNotMatch(loaded, /TES::GetSingleton\(\)->ForEachReference|tes->ForEachReference/, 'never the sky cell');
  assert.match(banners, /AddEventSink<RE::TESCellFullyLoadedEvent>\(&sink\);/);
  assert.match(between(banners, 'const RE::TESCellFullyLoadedEvent* a_event', 'const RE::TESContainerChangedEvent*'), /GameThread::Defer\([\s\S]+DressIn\(cell, "its cell loaded"\)/, 'on the game thread');
  assert.match(banners, /logger::info\("standing banners: \{:08X\}: its 3D \{\}"/, 'a line when its 3D loads');
  assert.match(between(banners, 'void Refresh()', 'void SetLanguage('), /GameThread::After\("standing banners after a load"[\s\S]+DressLoaded\("the game loaded"\)/);
  const herald = read('Herald.cpp');
  assert.match(between(herald, 'void OnGameLoaded()', 'StandingBanners::Refresh();'), /Worn::Refresh\(\);/);
});

test('DHR-116: the worn sinks read no worn armour; what an actor wears is looked at on the pump', () => {
  const worn = read('Worn.cpp');
  const sink = between(worn, 'struct Sink final', 'void Install()');
  for (const call of ['GetWornArmor', 'Wears(', 'WearsOurs(', 'Look()', 'IsPlayerRef()'])
    assert.ok(!sink.includes(call), `no ${call} in a sink`);
  assert.match(sink, /GameThread::Defer\("an equip", \[ref = a_event->actor, base = a_event->baseObject, equipped = a_event->equipped\] \{ Equipped\(ref, base, equipped\); \}\);/);
  assert.match(sink, /GameThread::Defer\("an actor's 3D loaded", \[handle = actor->CreateRefHandle\(\)\] \{ Loaded\(handle\); \}\);/);
  assert.match(between(worn, 'void Equipped(', 'void Loaded('), /if \(!Ours\(a_base\) && !WearsOurs\(actor\)\) return;/);
  assert.match(between(worn, 'void Loaded(', 'struct Sink final'), /actor->IsPlayerRef\(\) \|\| WearsOurs\(actor\.get\(\)\)/);
  assert.match(between(worn, 'void Install()', 'std::optional<std::string> PreviewSpec('), /Look\(\);/, 'Look() at kDataLoaded');
});

test('DHR-118: the jobs that change the save are dropped if another save loads first, and a failed load is not looked at', () => {
  const thread = read('GameThread.h');
  assert.match(between(thread, 'inline void DeferInThisSave(', 'enum class Saves'), /\[save = Save\(\), work = std::move\(a_work\)\] \{\s+if \(save != Save\(\)\) return;/);
  const banners = read('StandingBanners.cpp');
  for (const where of ['a dropped packed banner", [handle = a_event->reference]', 'a follower setting up a standing banner', 'taking down a standing banner'])
    assert.ok(banners.includes(`GameThread::DeferInThisSave("${where}`), `${where} carries the save`);
  assert.ok(!/GameThread::Defer\("(a follower setting up|taking down) a standing banner"/.test(banners));
  // DHUB-215: DovahHub passes kPostLoadGame's result to the feature (src/FeatureHost.cpp, hub/Lifecycle.inc)
  const feature = read('Feature.cpp');
  const load = feature.indexOf('if (!a_loaded) {');
  assert.ok(load > 0 && load < feature.indexOf('Herald::OnGameLoaded();'), 'a failed load returns before OnGameLoaded');
  assert.ok(fs.readFileSync(path.join(ROOT, 'src/hub/Lifecycle.inc'), 'utf8').includes('DovahHub::FeatureHost::OnPostLoadGame(g_saveReady.load())'), 'with the load\'s own answer');
});

test('DHR-119: a follower sets up a banner only while they still hold the packed one', () => {
  const banners = read('StandingBanners.cpp');
  const give = between(banners, 'void GiveTo(', 'bool InParty(');
  const held = give.indexOf('if (Holds(follower.get(), Get().packed) <= 0) {');
  assert.ok(held > 0, 'GiveTo checks the follower still holds it');
  assert.ok(held < give.indexOf('RemoveItem(Get().packed'), 'before it is taken from them');
  assert.ok(held < give.indexOf('AddObjectToContainer(Get().packed'), 'and before anything is given back');
  assert.match(between(banners, 'std::int32_t Holds(', 'void GiveTo('), /GetInventoryCounts\(/);
});

test('DHR-120: with no wall behind the spot, the banner there stays until the stand by the way in exists', () => {
  const homes = read('HomeBanners.cpp');
  const other = between(homes, 'RE::TESObjectREFR* VisitOther(', 'void Visit(');
  // every way out before the stand stands returns nothing and takes nothing down but in the cases that remove all
  assert.match(other, /could not place the banner stand by the way in", home\);\s+return nullptr;/);
  assert.match(other, /if \(!ref\) \{\s+DressAndLog\(old, home\);\s+return nullptr;/);
  assert.ok(other.indexOf('Remove(previous)') > other.lastIndexOf('return nullptr;'), 'the others go only after the stand exists');
  assert.match(other, /return ref\.get\(\);\s+\}\s*$/);
  // only an old static stand is swapped in place, never the wall banner
  assert.match(other, /const auto legacy = std::ranges::find_if\(ours, \[\]\(auto\* ref\) \{ return ref->GetBaseObject\(\) == LegacyStand\(\); \}\);/);
  assert.match(other, /else if \(MovableStands\(\) && legacy != ours\.end\(\)\) \{\s+\/\/[^\n]*\n\s+auto\* old = \*legacy;/);
  const visit = between(homes, 'void Visit(', 'struct Sink final');
  const branch = between(visit, 'if (!WallBehind(', 'if (!ref) {');
  assert.ok(!branch.includes('Remove('), 'the no-wall branch removes nothing itself');
  assert.match(branch, /if \(!VisitOther\(a_cell\)\) logger::warn\(/);
});
