#include "pch.h"
#include "Plugin.h"

#include "Timer.h"  // DHUB-217: DovahHub's one timer thread (src/Timer.h)

#include "Bounties.h"
#include "GameThread.h"

#include <array>
#include <chrono>
#include <thread>

#include "Hub.h"
#include "Saves.h"
#include "Util.h"

namespace keepsakes::bounties
{
    namespace
    {
        constexpr std::uint32_t kRecord = 'BNTY';

        // Skyrim.esm: CrimeFaction<Hold> and <Hold>HoldLocation (read with tools/esp/scan_plugin.py)
        constexpr std::array<HoldInfo, 9> kHolds{ {
            { "Whiterun", 0x0267EA, 0x016772 },
            { "Rift", 0x02816B, 0x01676C },
            { "Haafingar", 0x029DB0, 0x016770 },
            { "Eastmarch", 0x0267E3, 0x01676A },
            { "Reach", 0x02816C, 0x016769 },
            { "Falkreath", 0x028170, 0x01676F },
            { "Hjaalmarch", 0x02816D, 0x01676E },
            { "Pale", 0x02816E, 0x01676D },
            { "Winterhold", 0x02816F, 0x01676B },
        } };

        bounty::Table                                           g_table;
        std::vector<std::function<void(const bounty::Change&)>> g_listeners;
        std::atomic<std::int64_t>                               g_lastKill{ 0 };  // steady-clock seconds of the player's last kill
        std::atomic<bool>                                       g_ready{ false };  // a game is loaded

        std::int64_t Seconds() { return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

        RE::TESFaction* Faction(const HoldInfo& a_hold)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            return data ? data->LookupForm<RE::TESFaction>(a_hold.faction, "Skyrim.esm") : nullptr;
        }

        // the faction's own murder fine, or the game's default when it uses the defaults
        std::int32_t MurderFine(const RE::TESFaction* a_faction)
        {
            if (a_faction && !a_faction->UsesCrimeGoldDefaults() && a_faction->crimeData.crimevalues.murderCrimeGold > 0) return a_faction->crimeData.crimevalues.murderCrimeGold;
            if (auto* settings = RE::GameSettingCollection::GetSingleton())
                if (const auto* s = settings->GetSetting("iCrimeGoldMurder")) return s->GetInteger();  // DHUB-217: 8b032fa names it GetInteger
            return 1000;
        }

        void Tell(const bounty::Change& a_change)
        {
            logger::info("Bounty: {} ({}): {} -> {} ({} gold{})", a_change.hold, HoldName(a_change.hold), bounty::Name(a_change.from), bounty::Name(a_change.to),
                a_change.total, a_change.murderSeen ? ", a murder" : "");
            for (const auto& listener : g_listeners) listener(a_change);
        }

        struct Sinks final : RE::BSTEventSink<RE::TESDeathEvent>, RE::BSTEventSink<RE::TESCellAttachDetachEvent>
        {
            RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* a_event, RE::BSTEventSource<RE::TESDeathEvent>*) override
            {
                if (a_event && a_event->dead && a_event->actorKiller && a_event->actorKiller->IsPlayerRef()) g_lastKill = Seconds();
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESCellAttachDetachEvent* a_event, RE::BSTEventSource<RE::TESCellAttachDetachEvent>*) override
            {
                if (a_event && a_event->attached && a_event->reference && a_event->reference->IsPlayerRef()) gamethread::Run("bounty poll", [] { Poll("cell attached"); });
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // DHUB-217: one beat of DovahHub's shared timer (src/Timer.h, DHUB-193), in place of a sleeping thread of its own
        void Timer()
        {
            if (g_ready) gamethread::Run("bounty poll", [] { Poll("timer"); });
        }
    }

    std::span<const HoldInfo> Holds() { return kHolds; }

    const HoldInfo* Info(std::string_view a_key)
    {
        const auto it = std::ranges::find(kHolds, a_key, &HoldInfo::key);
        return it == kHolds.end() ? nullptr : &*it;
    }

    std::string HoldName(std::string_view a_key)
    {
        const auto* info = Info(a_key);
        auto*       data = RE::TESDataHandler::GetSingleton();
        const auto* location = info && data ? data->LookupForm<RE::BGSLocation>(info->location, "Skyrim.esm") : nullptr;
        const char* name = location ? location->GetName() : nullptr;
        return name && *name ? name : std::string(a_key);
    }

    std::string PlayerHold()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!player || !data) return {};
        for (auto* location = player->GetCurrentLocation(); location; location = location->parentLoc) {
            for (const auto& hold : kHolds)
                if (location->GetFormID() == data->LookupFormID(hold.location, "Skyrim.esm")) return std::string(hold.key);
        }
        return {};
    }

    const bounty::Table& Table() { return g_table; }

    void OnChange(std::function<void(const bounty::Change&)> a_listener) { g_listeners.push_back(std::move(a_listener)); }

    void Poll(std::string_view a_why)
    {
        if (!g_ready) return;
        const bool killed = Seconds() - g_lastKill.load() <= 30;
        const auto settings = hub::Current();
        const auto now = util::Now();
        for (const auto& hold : kHolds) {
            auto* faction = Faction(hold);
            if (!faction) continue;
            const auto change = g_table.Observe(hold.key, faction->GetCrimeGoldViolent(), faction->GetCrimeGoldNonViolent(), killed, MurderFine(faction), settings, now);
            if (change) {
                logger::info("Bounty: read on {}", a_why);
                Tell(*change);
            }
        }
    }

    void Reapply()
    {
        for (const auto& change : g_table.Reapply(hub::Current(), util::Now())) Tell(change);
    }

    void Register()
    {
        saves::Register({ kRecord, bounty::Table::kVersion, [] { return g_table.Write(); },
            [](const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version) { return g_table.Read(a_bytes, a_version); },
            [] { g_table.Clear(); g_ready = false; g_lastKill = 0; }, false });  // every hold is sampled, even with zero bounty
        saves::OnLoaded([] {
            g_ready = true;
            std::size_t posted = 0;
            for (const auto& hold : g_table.Holds()) posted += hold.tier != bounty::Tier::None;
            logger::info("Bounty: {} hold{} with a poster tier in this save", posted, posted == 1 ? "" : "s");
        });
    }

    void Install()
    {
        static Sinks sinks;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESDeathEvent>(&sinks);
            events->AddEventSink<RE::TESCellAttachDetachEvent>(&sinks);
        }
        hub::OnSettingsChanged([](const Settings& a_before, const Settings& a_after) {
            if (a_before.posterWanted != a_after.posterWanted || a_before.posterDeadOrAlive != a_after.posterDeadOrAlive) Reapply();
        });
        DovahHub::Timer::Shared().Every(std::chrono::seconds(10), Timer, DovahHub::Timer::LogName("Keepsakes: the bounty poll"));
        std::size_t found = 0;
        for (const auto& hold : kHolds) found += Faction(hold) != nullptr;
        logger::info("Bounty: watching {} of {} holds' crime gold", found, kHolds.size());
    }
}
