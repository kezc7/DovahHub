#include "pch.h"
#include "FightLog.h"

#include "CombatCapture.h"
#include "core/History.h"
#include "core/Localization.h"
#include "core/Place.h"

namespace dovah::fights
{
    namespace
    {
        constexpr std::uint32_t kUniqueId = 'DDMG';
        constexpr std::uint32_t kRecord = 'HIST';
        constexpr std::uint32_t kRecordVersion = 1;
        // far more than 25 fights and 30 days can take, anything bigger is damage
        constexpr std::uint32_t kMaxRecordBytes = 1024 * 1024;

        // the serialization callbacks and the overlay both run on the main thread, the lock is cheap insurance
        std::mutex g_lock;
        core::History g_history;
        core::GameMoment g_moment;
        bool g_haveMoment = false;

        // as numbers, so the tab can show it in the chosen language
        [[nodiscard]] std::string GameDate()
        {
            auto* calendar = RE::Calendar::GetSingleton();
            if (!calendar) return {};
            return core::StoredDate(static_cast<int>(calendar->GetYear()), static_cast<int>(calendar->GetMonth()) + 1,
                                    static_cast<int>(calendar->GetDay()));
        }

        // ---- the fight's place (DDA-22) -------------------------------------------------------------
        constexpr RE::FormID kLocTypeHold = 0x00016771;  // Skyrim.esm keyword LocTypeHold
        constexpr RE::FormID kTamriel = 0x0000003C;      // Skyrim.esm worldspace Tamriel

        [[nodiscard]] std::string Name(const RE::TESForm* form)
        {
            const char* name = form ? form->GetName() : nullptr;
            return name ? std::string(name) : std::string();
        }

        // the hold a location lies in: itself or the first location above it with the LocTypeHold keyword
        [[nodiscard]] RE::BGSLocation* HoldOf(RE::BGSLocation* location)
        {
            const auto* hold = RE::TESForm::LookupByID<RE::BGSKeyword>(kLocTypeHold);
            if (!hold) return nullptr;
            for (int depth = 0; location && depth < 16; ++depth, location = location->parentLoc) {
                if (location->HasKeyword(hold)) return location;
            }
            return nullptr;
        }

        struct Marker
        {
            std::string name;
            RE::BGSLocation* location{};
        };

        // The nearest named map marker in the worldspace (they're its persistent references). One the player's map
        // shows wins over a closer one it doesn't, so the name is a place the player knows.
        [[nodiscard]] Marker NearestMarker(RE::TESWorldSpace* world, const RE::NiPoint3& at)
        {
            Marker known;
            Marker any;
            float knownDistance = std::numeric_limits<float>::max();
            float anyDistance = std::numeric_limits<float>::max();
            auto* cell = world ? world->persistentCell : nullptr;
            if (!cell) return {};
            cell->ForEachReference([&](RE::TESObjectREFR* reference) {
                const auto* extra = reference ? reference->extraList.GetByType<RE::ExtraMapMarker>() : nullptr;
                const auto* data = extra ? extra->mapData : nullptr;
                const char* name = data ? data->locationName.GetFullName() : nullptr;
                if (!name || !*name) return RE::BSContainer::ForEachResult::kContinue;
                const float distance = reference->GetPosition().GetSquaredDistance(at);
                const auto take = [&](Marker& best, float& bestDistance) {
                    if (distance >= bestDistance) return;
                    bestDistance = distance;
                    auto* location = reference->GetEditorLocation();
                    best = { name, location ? location : reference->GetCurrentLocation() };
                };
                take(any, anyDistance);
                if (data->flags.all(RE::MapMarkerData::Flag::kVisible)) take(known, knownDistance);
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return known.name.empty() ? any : known;
        }

        // what the game tells of where the player is, for core::PlaceName
        [[nodiscard]] core::PlaceFacts Facts(RE::PlayerCharacter* player)
        {
            core::PlaceFacts facts;
            auto* location = player->GetCurrentLocation();
            auto* cell = player->GetParentCell();
            facts.location = Name(location);
            facts.cell = Name(cell);
            if (!facts.location.empty() || !facts.cell.empty()) return facts;
            auto* world = player->GetWorldspace();
            facts.world = Name(world);
            facts.tamriel = world && world->GetFormID() == kTamriel;
            auto* hold = HoldOf(location);
            if (!hold && cell) hold = HoldOf(cell->GetLocation());
            if (world) {
                const auto marker = NearestMarker(world, player->GetPosition());
                facts.marker = marker.name;
                if (!hold) hold = HoldOf(marker.location);
            }
            facts.hold = Name(hold);
            return facts;
        }

        // Looked up again only when the player's cell or the language changes: the marker search walks the
        // worldspace's persistent references, and a fight's hits look the place up every frame.
        struct PlaceCache
        {
            // by FormID (DDA-37): an unloaded cell's address can be given to another cell
            RE::FormID cell{};
            core::Language language{};
            std::string name;
        };
        PlaceCache g_placeCache;

        [[nodiscard]] std::string Place(RE::PlayerCharacter* player)
        {
            if (!player) return {};
            const auto* cell = player->GetParentCell();
            const auto cellId = cell ? cell->GetFormID() : RE::FormID{};
            const auto language = CombatCapture::GetSingleton().GetConfig().language;
            if (cellId != 0 && cellId == g_placeCache.cell && language == g_placeCache.language) return g_placeCache.name;
            const auto facts = Facts(player);
            const core::PlaceWords words{ core::Text(language, "place.near"), core::Text(language, "place.nearOnly"),
                                          core::Text(language, "place.wilds") };
            auto name = core::PlaceName(facts, words);
            if (facts.location.empty() && facts.cell.empty()) {
                SKSE::log::info("DovahDamage: a fight's place, from the map: '{}' (marker '{}', hold '{}', worldspace '{}')", name, facts.marker,
                                facts.hold, facts.world);
            }
            g_placeCache = { cellId, language, name };
            return name;
        }

        const core::GameMoment& Moment()
        {
            if (!g_haveMoment) {
                auto* calendar = RE::Calendar::GetSingleton();
                g_moment = { calendar ? static_cast<double>(calendar->GetDaysPassed()) : 0.0, GameDate(),
                             Place(RE::PlayerCharacter::GetSingleton()), core::Clock::now() };
                g_haveMoment = true;
            }
            return g_moment;
        }

        void Save(SKSE::SerializationInterface* intfc)
        {
            std::string data;
            {
                std::scoped_lock lock(g_lock);
                data = g_history.Encode();
            }
            const auto size = static_cast<std::uint32_t>(data.size());
            if (!intfc->OpenRecord(kRecord, kRecordVersion) || !intfc->WriteRecordData(size) ||
                !intfc->WriteRecordData(data.data(), size)) {
                SKSE::log::warn("DovahDamage: could not write the fight history to the co-save");
            }
        }

        void Load(SKSE::SerializationInterface* intfc)
        {
            std::uint32_t type = 0;
            std::uint32_t version = 0;
            std::uint32_t length = 0;
            while (intfc->GetNextRecordInfo(type, version, length)) {
                if (type != kRecord) continue;
                std::uint32_t size = 0;
                if (version != kRecordVersion || !intfc->ReadRecordData(size) || size > kMaxRecordBytes || size + sizeof(size) > length) {
                    SKSE::log::warn("DovahDamage: skipped a fight history record (version {}, {} bytes)", version, length);
                    continue;
                }
                std::string data(size, '\0');
                if (intfc->ReadRecordData(data.data(), size) != size) {
                    SKSE::log::warn("DovahDamage: fight history record was cut short");
                    continue;
                }
                std::scoped_lock lock(g_lock);
                if (!g_history.Decode(data)) {
                    SKSE::log::warn("DovahDamage: fight history in the co-save couldn't be read, starting a new one");
                    g_history.Clear();
                    continue;
                }
                // followers and races from a plugin that has gone or moved
                const auto resolve = [&](std::uint32_t formId) {
                    RE::FormID resolved = 0;
                    return intfc->ResolveFormID(formId, resolved) ? resolved : 0U;
                };
                g_history.ResolveFollowers(resolve);
                g_history.ResolveRaces(resolve);
                g_history.ResolveArsenal(resolve);
                SKSE::log::info("DovahDamage: fight history loaded, {} fights, {} days", g_history.Fights().size(), g_history.Days().size());
            }
        }

        void Revert(SKSE::SerializationInterface*)
        {
            std::scoped_lock lock(g_lock);
            g_history.Clear();
            g_placeCache = {};
        }
    }

    void InstallSerialization()
    {
        auto* serialization = SKSE::GetSerializationInterface();
        if (!serialization) {
            SKSE::log::warn("DovahDamage: no SKSE serialization, fight history won't be saved");
            return;
        }
        serialization->SetUniqueID(kUniqueId);
        serialization->SetSaveCallback(&Save);
        serialization->SetLoadCallback(&Load);
        serialization->SetRevertCallback(&Revert);
    }

    void BeginFrame() noexcept
    {
        g_haveMoment = false;
    }

    void Record(const core::StatHit& hit)
    {
        const auto& at = Moment();
        std::scoped_lock lock(g_lock);
        g_history.Record(hit, at);
    }

    std::optional<std::string> Update()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return std::nullopt;
        const bool inCombat = player->IsInCombat();
        // DDA-45: time in a menu isn't the fight's
        auto* ui = RE::UI::GetSingleton();
        const bool paused = ui && ui->GameIsPaused();
        std::scoped_lock lock(g_lock);
        const auto closed = g_history.ClosedFights();
        // only look the date and place up when a fight might start
        if (inCombat && !g_history.OpenFight()) {
            g_history.Update(true, Moment(), paused);
        } else {
            g_history.Update(inCombat, core::GameMoment{ .now = core::Clock::now() }, paused);
        }
        if (g_history.ClosedFights() == closed) return std::nullopt;
        return g_history.LatestFightJson();
    }

    std::optional<LiveFight> Live()
    {
        std::scoped_lock lock(g_lock);
        const auto& open = g_history.OpenFight();
        if (!open) return std::nullopt;
        const auto now = core::Clock::now();
        const float seconds = now > g_history.OpenStart() ? std::chrono::duration<float>(now - g_history.OpenStart()).count() : 0.0F;
        return LiveFight{ open->dealt, std::min(g_history.OpenActive(), seconds), seconds };
    }

    SaveTotals Totals()
    {
        std::scoped_lock lock(g_lock);
        const auto& lifetime = g_history.Totals();
        return { lifetime.dealt, lifetime.taken, lifetime.hits, lifetime.kills, static_cast<std::uint32_t>(g_history.Fights().size()),
                 static_cast<std::uint32_t>(g_history.Races().size()) };
    }

    std::string SaveJson()
    {
        std::scoped_lock lock(g_lock);
        return g_history.Encode();
    }

    std::string RacesJson(std::size_t limit)
    {
        std::scoped_lock lock(g_lock);
        return g_history.RacesJson(limit);
    }

    std::string SnapshotJson(const core::StatTotals& session)
    {
        std::scoped_lock lock(g_lock);
        return g_history.SnapshotJson(session, core::Clock::now());
    }
}
