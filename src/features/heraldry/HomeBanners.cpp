#include "pch.h"
#include "Plugin.h"

#include "HomeBanners.h"

#include <algorithm>
#include <numbers>
#include <set>

#include "Cloth.h"
#include "GameThread.h"
#include "Ground.h"
#include "Herald.h"
#include "Textures.h"
#include "core/Homes.h"

namespace dovah::HomeBanners
{
    namespace
    {
        constexpr std::string_view kPlugin = "DovahHeraldry.esp";
        constexpr RE::FormID       kBanner = 0x800;  // DovahHeraldry_HomeBanner
        constexpr RE::FormID       kLegacyStand = 0x810;  // DHR-80: the original static stand, still in older saves
        constexpr RE::FormID       kStand = 0x811;  // DovahHeraldry_MovableHomeStand
        constexpr RE::FormID       kWallBanner = 0x812;  // DHR-107: DovahHeraldry_MovableHomeBanner
        // DHR-107: a wall spot is checked for its wall: a ray at the cloth's middle from this far in front of the spot to
        // this far behind it must meet something within kWallReach behind the spot's face
        constexpr float            kWallFront = 24.0f;
        constexpr float            kWallBehind = 16.0f;
        constexpr float            kWallReach = 12.0f;
        constexpr RE::FormID       kPlayerHouse = 0xFC1A3;  // Skyrim.esm's LocTypePlayerHouse
        constexpr std::string_view kCloth = "BannerCloth";  // the shape tools/blender/banner_model.py names
        // DHR-80: a home with no wall spot: the stand goes this far into the room from where you arrive, and to one side
        constexpr float            kInto = 170.0f;
        constexpr float            kAside = 110.0f;
        homes::PackedStands        g_packedStands;
        // DHR-104: automatic stands that can be taken down (on since the player approved the preview, 26 Nov). Off, a new stand
        // is the static one (0x810) as in 0.4.55; a movable one already in a save (0.4.56 and 0.4.57 placed them) stays
        // as it is and can still be taken down, and a home it was taken from stays without one.
        bool MovableStands() { return true; }  // a function, so the compiler doesn't warn of a constant condition

        RE::TESObjectSTAT* Base()
        {
            static RE::TESObjectSTAT* base = nullptr;
            static bool               looked = false;
            if (!looked) {
                looked = true;
                if (auto* data = RE::TESDataHandler::GetSingleton()) base = data->LookupForm<RE::TESObjectSTAT>(kBanner, kPlugin);
                if (base) logger::info("home banners: {} has the banner", kPlugin);
                else logger::warn("home banners: {} (or its banner) is not loaded; no banners in homes", kPlugin);
            }
            return base;
        }

        RE::TESObjectSTAT* LegacyStand()
        {
            static auto* stand = [] {
                auto* data = RE::TESDataHandler::GetSingleton();
                return data ? data->LookupForm<RE::TESObjectSTAT>(kLegacyStand, kPlugin) : nullptr;
            }();
            return stand;
        }

        bool Ours(const RE::TESObjectREFR* a_ref)
        {
            const auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
            return base && (base == Base() || base == WallBase() || base == StandBase() || base == LegacyStand());
        }

        // DHR-80: any home of the player's, from any mod: the cell's location is a player house
        bool PlayerHouse(RE::TESObjectCELL* a_cell)
        {
            static RE::BGSKeyword* keyword = RE::TESDataHandler::GetSingleton() ? RE::TESDataHandler::GetSingleton()->LookupForm<RE::BGSKeyword>(kPlayerHouse, "Skyrim.esm") : nullptr;
            auto* location = a_cell ? a_cell->GetLocation() : nullptr;
            return keyword && location && location->HasKeyword(keyword);
        }

        std::string NameOf(RE::TESObjectCELL* a_cell, std::string_view a_key)
        {
            const char* editor = a_cell ? a_cell->GetFormEditorID() : nullptr;
            if (editor && *editor) return editor;
            const char* name = a_cell ? a_cell->GetName() : nullptr;
            return name && *name ? std::format("{} ({})", name, a_key) : std::string(a_key);
        }

        // the cell as core/Homes.cpp names it: the file that first defines it and its id there
        std::string CellKey(const RE::TESObjectCELL* a_cell)
        {
            const auto* file = a_cell ? a_cell->GetFile(0) : nullptr;
            return file ? std::format("{}|0x{:X}", file->GetFilename(), a_cell->GetLocalFormID()) : std::string{};
        }

        RE::TESFaction* PlayerFaction()
        {
            auto* defaults = RE::BGSDefaultObjectManager::GetSingleton();
            return defaults ? defaults->GetObject<RE::TESFaction>(RE::DEFAULT_OBJECT::kPlayerFaction) : nullptr;
        }

        // A bought home is the player's when its rooms are (the purchase gives them to the player or the player's
        // faction, the evidence DovahHub's Homes uses); a Hearthfire hall, once any variant of its main hall's wall stands.
        // DHR-80: the rooms are the player's: owned by them, the player's faction, or a faction they belong to (a
        // modded home like Hjertesten Hall gives the player its own owner faction when it's bought)
        bool RoomsAreYours(RE::TESObjectCELL* a_cell, std::string& a_why)
        {
            auto*       owner = a_cell->GetOwner();
            auto*       player = RE::PlayerCharacter::GetSingleton();
            const auto* base = player ? player->GetActorBase() : nullptr;
            if (owner && (owner == base || owner == PlayerFaction())) {
                a_why = "its rooms are yours";
                return true;
            }
            if (auto* faction = owner ? owner->As<RE::TESFaction>() : nullptr; faction && player && player->IsInFaction(faction)) {
                a_why = std::format("its rooms belong to {:08X}, a faction you're in", faction->GetFormID());
                return true;
            }
            a_why = owner ? std::format("its rooms belong to someone else ({:08X})", owner->GetFormID()) : "its rooms have no owner yet";
            return false;
        }

        bool Owned(RE::TESObjectCELL* a_cell, const homes::Spot& a_spot, std::string& a_why)
        {
            if (!a_spot.anchors.empty()) {
                auto* data = RE::TESDataHandler::GetSingleton();
                for (const auto wall : a_spot.anchors) {
                    const auto key = homes::ParseFormKey(wall);
                    auto*      ref = key && data ? data->LookupForm<RE::TESObjectREFR>(key->id, key->file) : nullptr;
                    if (ref && !ref->IsDisabled()) {
                        a_why = std::format("its main hall stands ({})", wall);
                        return true;
                    }
                }
                a_why = "its main hall isn't built yet";
                return false;
            }
            return RoomsAreYours(a_cell, a_why);
        }

        std::vector<RE::TESObjectREFR*> OursIn(RE::TESObjectCELL* a_cell)
        {
            std::vector<RE::TESObjectREFR*> out;
            a_cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
                if (Ours(a_ref) && !a_ref->IsDeleted() && !a_ref->IsDisabled()) out.push_back(a_ref);
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return out;
        }

        // DHR-80: where you arrive in this cell from outside (the far side of its door's teleport), facing into the room
        std::optional<std::pair<RE::NiPoint3, float>> Arrival(RE::TESObjectCELL* a_cell)
        {
            std::optional<std::pair<RE::NiPoint3, float>> found, fallback;
            a_cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
                const auto* teleport = a_ref ? a_ref->extraList.GetByType<RE::ExtraTeleport>() : nullptr;
                const auto  other = teleport && teleport->teleportData ? teleport->teleportData->linkedDoor.get() : nullptr;
                const auto* back = other ? other->extraList.GetByType<RE::ExtraTeleport>() : nullptr;
                if (!back || !back->teleportData) return RE::BSContainer::ForEachResult::kContinue;
                const std::pair<RE::NiPoint3, float> here{ back->teleportData->position, back->teleportData->rotation.z };
                const auto* outside = other->GetParentCell();
                if (outside && !outside->IsInteriorCell()) {
                    found = here;  // the door to the outside: the way in
                    return RE::BSContainer::ForEachResult::kStop;
                }
                if (!fallback) fallback = here;
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return found ? found : fallback;
        }

        // DHR-93: a spot for the stand on the way in, clear of walls and furniture and on a floor near the arrival's
        // height (not over stairs): tried to the right, to the left, then straight in, nearer. a_checked: false when
        // nothing could be cast (no collision yet), and the first spot is used as it is.
        RE::NiPoint3 StandSpot(RE::TESObjectCELL* a_cell, const RE::NiPoint3& a_arrival, const RE::NiPoint3& a_forward, const RE::NiPoint3& a_right, bool& a_checked)
        {
            constexpr float kEye = 64.0f;     // a ray at chest height: over rugs and thresholds, into walls and tables
            constexpr float kRoom = 30.0f;    // the stand's own room round its pole
            constexpr float kStep = 48.0f;    // a floor more than this above or below the arrival is a stair
            const std::pair<float, float> tries[] = { { kInto, kAside }, { kInto, -kAside }, { 120.0f, 0.0f }, { 80.0f, 0.0f } };
            const RE::NiPoint3 up{ 0.0f, 0.0f, kEye };
            a_checked = Ground::CanCast(a_cell);
            for (const auto& [into, aside] : tries) {
                if (!a_checked) break;
                auto       at = a_arrival + a_forward * into + a_right * aside;
                auto       way = at - a_arrival;
                const auto length = way.Length();  // (not "far": a Windows header's macro)
                way = length > 0.0f ? way / length : a_forward;
                if (Ground::FirstHit(a_cell, a_arrival + up, at + way * kRoom + up)) continue;  // a wall or furniture on the way
                if (Ground::FirstHit(a_cell, at - a_right * kRoom + up, at + a_right * kRoom + up)) continue;  // or beside it
                const auto floor = Ground::Below(a_cell, at, kEye, kEye + 2.0f * kStep);
                if (!floor || std::abs(*floor - a_arrival.z) > kStep) continue;
                at.z = *floor;
                return at;
            }
            if (a_checked) logger::warn("home banners: no clear spot by the way in; the stand goes where it always did");
            a_checked = false;
            return a_arrival + a_forward * kInto + a_right * kAside;
        }

        RE::NiPointer<RE::TESObjectREFR> SpawnStand(RE::TESObjectCELL* a_cell, const RE::NiPoint3& a_at, const RE::NiPoint3& a_angle)
        {
            auto*               data = RE::TESDataHandler::GetSingleton();
            RE::TESBoundObject* base = MovableStands() ? static_cast<RE::TESBoundObject*>(StandBase()) : LegacyStand();
            if (!data || !base) return {};
            return data->CreateReferenceAtLocation(base, a_at, a_angle, a_cell, nullptr, nullptr, nullptr, RE::ObjectRefHandle(), true, true).get();
        }

        RE::NiPointer<RE::TESObjectREFR> PlaceStand(RE::TESObjectCELL* a_cell, RE::NiPoint3& a_at, float& a_heading, bool& a_checked)
        {
            const auto arrival = Arrival(a_cell);
            if (!arrival) return {};
            const float        h = arrival->second;
            const RE::NiPoint3 forward{ std::sin(h), std::cos(h), 0.0f };
            const RE::NiPoint3 right{ std::cos(h), -std::sin(h), 0.0f };
            a_at = StandSpot(a_cell, arrival->first, forward, right, a_checked);
            a_heading = h + std::numbers::pi_v<float>;  // its front to whoever comes in
            return SpawnStand(a_cell, a_at, RE::NiPoint3{ 0.0f, 0.0f, a_heading });
        }

        void Remove(RE::TESObjectREFR* a_ref)
        {
            a_ref->Disable();
            a_ref->SetDelete(true);
        }

        // DHR-107: made where it hangs, with its angle, in the home's cell. Before, it was placed at the player and then given
        // its angle and position on the reference, which doesn't turn 3D already loaded: the Breezehome banner of the
        // 3 Dec run hung off its wall and was then kept as it was on every visit.
        RE::NiPointer<RE::TESObjectREFR> Place(RE::TESObjectCELL* a_cell, const homes::Spot& a_spot)
        {
            auto*               data = RE::TESDataHandler::GetSingleton();
            RE::TESBoundObject* base = WallBase() ? static_cast<RE::TESBoundObject*>(WallBase()) : Base();
            if (!data || !base) return {};
            const RE::NiPoint3 at{ a_spot.x, a_spot.y, a_spot.z };
            const RE::NiPoint3 angle{ 0.0f, 0.0f, a_spot.heading * std::numbers::pi_v<float> / 180.0f };
            return data->CreateReferenceAtLocation(base, at, angle, a_cell, nullptr, nullptr, nullptr, RE::ObjectRefHandle(), true, true).get();
        }

        // DHR-107: whether a banner hangs where its spot is, at its angle (a unit and a degree of give)
        bool OnSpot(const RE::TESObjectREFR* a_ref, const homes::Spot& a_spot)
        {
            const auto   pos = a_ref->GetPosition();
            const float  want = a_spot.heading * std::numbers::pi_v<float> / 180.0f;
            const float  turn = std::remainder(a_ref->GetAngleZ() - want, 2.0f * std::numbers::pi_v<float>);
            return pos.GetDistance(RE::NiPoint3{ a_spot.x, a_spot.y, a_spot.z }) < 1.0f && std::abs(turn) < 0.0175f;
        }

        // DHR-107: is there a wall behind the spot? A home mod can move or take away the wall the table found. When the
        // cell's collision isn't there yet, nothing can be said, and the spot is trusted.
        bool WallBehind(RE::TESObjectCELL* a_cell, const homes::Spot& a_spot, const RE::TESObjectREFR* a_skip, bool& a_checked)
        {
            a_checked = Ground::CanCast(a_cell);
            if (!a_checked) return true;
            const float        h = a_spot.heading * std::numbers::pi_v<float> / 180.0f;
            const RE::NiPoint3 out{ std::sin(h), std::cos(h), 0.0f };  // the way the banner faces, out of the wall
            const RE::NiPoint3 middle{ a_spot.x, a_spot.y, a_spot.z - 37.0f };
            const auto         hit = Ground::FirstHit(a_cell, middle + out * kWallFront, middle - out * kWallBehind, a_skip);
            const float        length = kWallFront + kWallBehind;
            return hit && *hit * length <= kWallFront + kWallReach;
        }

        // DHR-80: a banner placed this visit has no 3D until the game loads it, a few frames later, and the 3D-loaded event
        // never came for one in the 21 Nov run ("not dressed yet (its 3D isn't loaded yet)" and nothing after, so the
        // stand stood blank; DHR-61 saw the same for a dropped shield). So it is looked at once a frame, one hand-off a
        // frame on the pump, until its 3D is there.
        constexpr int          kLoadFrames = 900;  // about fifteen seconds
        std::set<RE::FormID>   g_waiting;          // banners waiting for their 3D; game thread

        void DressAndLog(RE::TESObjectREFR* a_ref, std::string_view a_home);

        void DressWhenLoaded(RE::ObjectRefHandle a_banner, RE::FormID a_id, std::string a_home, int a_left)
        {
            GameThread::Defer("dressing a home banner", [a_banner, a_id, home = std::move(a_home), a_left] {
                auto banner = a_banner.get();
                if (!banner || banner->IsDisabled() || banner->IsDeleted()) {
                    g_waiting.erase(a_id);
                    return;
                }
                if (!banner->Get3D()) {
                    if (a_left > 0) {
                        DressWhenLoaded(a_banner, a_id, home, a_left - 1);
                    } else {
                        g_waiting.erase(a_id);
                        logger::warn("home banners: {}: its 3D still isn't loaded; it's dressed when it is, or on your next visit", home);
                    }
                    return;
                }
                g_waiting.erase(a_id);
                DressAndLog(banner.get(), home);
            });
        }

        void DressAndLog(RE::TESObjectREFR* a_ref, std::string_view a_home)
        {
            GameThread::Note("dressing a home banner");
            if (!a_ref) return;
            if (!a_ref->Get3D()) {
                if (g_waiting.insert(a_ref->GetFormID()).second) {
                    logger::info("home banners: {}: dressed once its 3D is loaded (not yet)", a_home);
                    DressWhenLoaded(a_ref->CreateRefHandle(), a_ref->GetFormID(), std::string(a_home), kLoadFrames);
                }
                return;
            }
            // DHR-82: its cloth moves, whatever it shows
            if (const auto sway = Cloth::Sway(a_ref); sway != "already") logger::info("home banners: {}: {}", a_home, sway);
            const auto path = Textures::Current();
            if (!path) {
                logger::info("home banners: {}: plain linen for now (no texture yet: no arms yet, or still being drawn)", a_home);
                return;
            }
            const auto result = Cloth::Dress(a_ref->Get3D(), kCloth, *path);
            if (result != "already") logger::info("home banners: {}: {} ({})", a_home, result == "dressed" ? "shows your design" : "not dressed", result == "dressed" ? *path : std::string(result));
        }

        // DHR-80: a home of the player's that has no wall spot: a banner stand just inside its way in
        // DHR-120: the stand by the way in, once it stands (nullptr when none could be set up, or none is wanted)
        RE::TESObjectREFR* VisitOther(RE::TESObjectCELL* a_cell)
        {
            const auto key = CellKey(a_cell);
            const auto home = NameOf(a_cell, key);
            auto       ours = OursIn(a_cell);
            if (!Herald::CurrentSettings().homeBanners || g_packedStands.contains(a_cell->GetFormID())) {
                for (auto* ref : ours) Remove(ref);
                if (!ours.empty()) logger::info("home banners: {}: automatic stand removed", home);
                return nullptr;
            }
            std::string why;
            if (!RoomsAreYours(a_cell, why)) {
                logger::info("home banners: {}: a player home, no banner, {}", home, why);
                for (auto* ref : ours) Remove(ref);
                return nullptr;
            }
            // DHR-104: with movable stands off, the static stand is one already standing too, and stays
            const auto placed = std::ranges::find_if(ours, [](auto* ref) {
                const auto* base = ref->GetBaseObject();
                return base == StandBase() || (!MovableStands() && base == LegacyStand());
            });
            // DHR-120: only an old static stand is swapped where it stands; a wall banner kept until this stand exists isn't one
            const auto legacy = std::ranges::find_if(ours, [](auto* ref) { return ref->GetBaseObject() == LegacyStand(); });
            RE::NiPointer<RE::TESObjectREFR> ref;
            if (placed != ours.end()) {
                ref.reset(*placed);
                logger::info("home banners: {}: already standing ({})", home, why);
            } else if (MovableStands() && legacy != ours.end()) {
                // Swap the old static only after the movable stand has been created at the same position and angle.
                auto* old = *legacy;
                ref = SpawnStand(a_cell, old->GetPosition(), old->GetAngle());
                if (!ref) {
                    DressAndLog(old, home);
                    return nullptr;
                }
                logger::info("home banners: {}: the existing stand can now be taken down", home);
            } else {
                RE::NiPoint3 at;
                float        heading = 0.0f;
                bool         checked = false;
                ref = PlaceStand(a_cell, at, heading, checked);
                if (!ref) {
                    logger::warn("home banners: {}: could not place the banner stand by the way in", home);
                    return nullptr;
                }
                logger::info("home banners: {}: banner stand set inside the way in at ({:.0f}, {:.0f}, {:.0f}) facing {:.0f} ({}; {})", home, at.x, at.y, at.z,
                             heading * 180.0f / std::numbers::pi_v<float>, why, checked ? "clear of walls, on the floor" : "the spot unchecked");
            }
            for (auto* previous : ours) {
                if (previous != ref.get()) Remove(previous);  // one automatic banner per home, once this stand stands
            }
            DressAndLog(ref.get(), home);
            return ref.get();
        }

        void Visit(RE::TESObjectCELL* a_cell)
        {
            if (!a_cell || !a_cell->IsInteriorCell() || !Base()) return;
            const auto* spot = homes::SpotForCell(CellKey(a_cell));
            if (!spot) {
                if (PlayerHouse(a_cell)) VisitOther(a_cell);
                return;
            }
            auto ours = OursIn(a_cell);
            if (!Herald::CurrentSettings().homeBanners) {
                for (auto* ref : ours) Remove(ref);
                if (!ours.empty()) logger::info("home banners: {}: taken down (Banners in my homes is off)", spot->home);
                return;
            }
            // DHR-107: the player took this home's banner down: none is hung again
            if (g_packedStands.contains(a_cell->GetFormID())) {
                for (auto* ref : ours) Remove(ref);
                logger::info("home banners: {}: none hung (you took this home's banner down)", spot->home);
                return;
            }
            std::string why;
            if (!Owned(a_cell, *spot, why)) {
                logger::info("home banners: {}: no banner, {}", spot->home, why);
                for (auto* ref : ours) Remove(ref);
                return;
            }
            // DHR-107: the banner that can be taken down; an older one (the static, or a stand) is swapped for it on its spot
            // (without the activator in the plugin, the static is the one kept, as before)
            const auto kept = std::ranges::find_if(ours, [](auto* r) { return r->GetBaseObject() == (WallBase() ? static_cast<RE::TESForm*>(WallBase()) : Base()); });
            RE::NiPointer<RE::TESObjectREFR> ref;
            if (kept != ours.end()) ref.reset(*kept);
            bool checked = false;
            if (!WallBehind(a_cell, *spot, ref ? ref.get() : (ours.empty() ? nullptr : ours.front()), checked)) {
                // a mod has changed the room: the wall isn't where the table has it. A stand by the way in instead.
                logger::warn("home banners: {}: no wall behind its spot at ({:.0f}, {:.0f}, {:.0f}) (a mod changes this room?); a standing banner by the way in instead",
                             spot->home, spot->x, spot->y, spot->z);
                // DHR-120: the wall banner stays until the stand exists; VisitOther takes it down once it does
                if (!VisitOther(a_cell)) logger::warn("home banners: {}: no stand could be set up; the banner stays where it was", spot->home);
                return;
            }
            if (!ref) {
                ref = Place(a_cell, *spot);
                if (!ref) {
                    logger::error("home banners: {}: the banner could not be placed", spot->home);
                    return;
                }
                logger::info("home banners: {}: hung at ({:.0f}, {:.0f}, {:.0f}) facing {:.0f} ({}; {})", spot->home, spot->x, spot->y, spot->z, spot->heading, why,
                             checked ? "a wall behind it" : "the wall unchecked");
            } else if (!OnSpot(ref.get(), *spot)) {
                // made again on its spot rather than turned where it is, which loaded 3D doesn't follow; the one off
                // its spot goes below, once this one hangs
                const auto was = ref->GetPosition();
                const auto wasFacing = ref->GetAngleZ() * 180.0f / std::numbers::pi_v<float>;
                auto       again = Place(a_cell, *spot);
                if (!again) {
                    logger::error("home banners: {}: off its spot at ({:.0f}, {:.0f}, {:.0f}) and could not be hung again", spot->home, was.x, was.y, was.z);
                } else {
                    logger::info("home banners: {}: put back on its wall from ({:.0f}, {:.0f}, {:.0f}) facing {:.0f}", spot->home, was.x, was.y, was.z, wasFacing);
                    ref = std::move(again);
                }
            } else {
                const auto at = ref->GetPosition();
                logger::info("home banners: {}: already hanging at ({:.0f}, {:.0f}, {:.0f}) facing {:.0f} ({})", spot->home, at.x, at.y, at.z,
                             ref->GetAngleZ() * 180.0f / std::numbers::pi_v<float>, why);
            }
            for (auto* previous : ours)
                if (previous != ref.get()) Remove(previous);  // one per home: an older static or stand goes once this one hangs
            DressAndLog(ref.get(), spot->home);
        }

        RE::TESObjectCELL* PlayerCell()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return player ? player->GetParentCell() : nullptr;
        }

        struct Sink final : RE::BSTEventSink<RE::TESCellFullyLoadedEvent>, RE::BSTEventSink<RE::TESObjectLoadedEvent>
        {
            // DHR-83: the visit places and removes references and dresses 3D, so it runs on the game thread, a frame
            // later, and only if the player is still in that cell then
            RE::BSEventNotifyControl ProcessEvent(const RE::TESCellFullyLoadedEvent* a_event, RE::BSTEventSource<RE::TESCellFullyLoadedEvent>*) override
            {
                if (!a_event || !a_event->cell) return RE::BSEventNotifyControl::kContinue;
                GameThread::Defer("a home's banner", [id = a_event->cell->GetFormID()] {
                    auto* cell = PlayerCell();
                    if (cell && cell->GetFormID() == id) Visit(cell);
                });
                return RE::BSEventNotifyControl::kContinue;
            }

            // the banner's 3D comes in after it is placed and on every visit: dress it then
            RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
            {
                if (!a_event || !a_event->loaded || !Base()) return RE::BSEventNotifyControl::kContinue;
                auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_event->formID);
                if (!Ours(ref)) return RE::BSEventNotifyControl::kContinue;
                auto*       cell = ref->GetParentCell();
                const auto* spot = cell ? homes::SpotForCell(CellKey(cell)) : nullptr;
                const auto  home = spot ? std::string(spot->home) : cell ? NameOf(cell, CellKey(cell)) : std::string("a home");
                // a moment later: the 3D is attached once this event's handlers have run
                GameThread::Defer("dressing a home banner", [handle = ref->CreateRefHandle(), home] {
                    if (auto banner = handle.get(); banner && !banner->IsDisabled() && !banner->IsDeleted()) DressAndLog(banner.get(), home);
                });
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        static Sink sink;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESCellFullyLoadedEvent>(&sink);
            events->AddEventSink<RE::TESObjectLoadedEvent>(&sink);
        }
        // a new design while the player stands in a home: dress its banner now
        Textures::OnReady([](const std::string& a_actor, Textures::Kind a_kind, const std::string&) {
            if (a_actor == "player" && a_kind == Textures::Kind::Cloth) Refresh();
        });
        Base();
        WallBase();
        StandBase();
        LegacyStand();
    }

    void Refresh()
    {
        if (auto* cell = PlayerCell()) Visit(cell);
    }

    RE::TESObjectACTI* StandBase()
    {
        static auto* stand = [] {
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* form = data ? data->LookupForm<RE::TESObjectACTI>(kStand, kPlugin) : nullptr;
            if (form) logger::info("home banners: {} has the movable banner stand for other homes", kPlugin);
            else logger::warn("home banners: {} has no movable banner stand", kPlugin);
            return form;
        }();
        return stand;
    }

    // true once the cell is kept as packed (already, or now); false only when it can't be kept, so the stand isn't
    // given as an item that its home would then put back
    RE::TESObjectACTI* WallBase()
    {
        static auto* banner = [] {
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* form = data ? data->LookupForm<RE::TESObjectACTI>(kWallBanner, kPlugin) : nullptr;
            if (form) logger::info("home banners: {} has the movable wall banner", kPlugin);
            else logger::warn("home banners: {} has no movable wall banner; the nine homes' banners are fixed", kPlugin);
            return form;
        }();
        return banner;
    }

    bool MarkStandPacked(RE::TESObjectCELL* a_cell)
    {
        if (!a_cell) return false;
        if (g_packedStands.contains(a_cell->GetFormID())) return true;
        if (g_packedStands.size() >= homes::kMaxPackedStands) return false;
        return g_packedStands.insert(a_cell->GetFormID()).second;
    }

    std::vector<std::uint8_t> WritePackedStands() { return homes::WritePackedStands(g_packedStands); }

    bool ReadPackedStands(std::span<const std::uint8_t> a_bytes, std::uint32_t a_version, const SKSE::SerializationInterface* a_intfc)
    {
        const auto saved = homes::ReadPackedStands(a_bytes, a_version);
        if (!saved) return false;
        homes::PackedStands resolved;
        for (const auto id : *saved) {
            RE::FormID now = 0;
            if (a_intfc && a_intfc->ResolveFormID(id, now) && now) resolved.insert(now);
        }
        g_packedStands = std::move(resolved);
        return true;
    }

    void ClearPackedStands() { g_packedStands.clear(); }

    void Reset() { GameThread::Run("resetting home banners", [] { g_waiting.clear(); }); }
}
