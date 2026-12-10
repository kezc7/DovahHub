#include "pch.h"
#include "SelfTest.h"

#include "CombatCapture.h"
#include "GameThread.h"
#include "Hub.h"
#include "Renderer.h"
#include "api/DovahDamage_API.h"
#include "core/Elements.h"
#include "core/ExceptionGuard.h"
#include "core/HubSettings.h"
#include "core/Localization.h"
#include "core/SelfTest.h"
#include "third_party/nlohmann/json.hpp"

// Api.cpp: the stats API's own entry point, so the test reads the same table another mod gets
extern "C" __declspec(dllexport) const void* DovahDamage_RequestApi(std::uint32_t version);

namespace dovah::selftest
{
    namespace
    {
        namespace st = core::selftest;
        using Clock = std::chrono::steady_clock;
        using namespace std::chrono_literals;

        // Skyrim.esm records, looked up in the load order
        constexpr RE::FormID kSkeever = 0x00023AB7;       // EncSkeever: no crime to hit; made neutral as it's placed (DDA-21)
        constexpr RE::FormID kIronSword = 0x00012EB7;     // IronSword, the physical hit's weapon
        constexpr RE::FormID kFirebolt = 0x00012FD0;      // Firebolt, 25 fire
        constexpr RE::FormID kIceSpike = 0x0002B96C;      // IceSpike, 25 frost
        constexpr RE::FormID kLightningBolt = 0x0002DD29; // LightningBolt, 25 shock
        constexpr RE::FormID kChaurusSpit = 0x0006F6FE;   // crChaurusPoisonSpit01, 5 poison a second for 5 s
        // each damage kind's spell (the physical step swings a sword instead)
        constexpr std::array<RE::FormID, 5> kSpells{ 0, kFirebolt, kIceSpike, kLightningBolt, kChaurusSpit };
        // DDA-19: a spell step whose projectile hasn't hit the skeever by now sends the spell's hit itself, with
        // this much damage. Fire's and frost's missiles land within a few frames; the 14 Nov run's Lightning Bolt
        // (a beam) and Chaurus spit (lobbed) never did.
        constexpr auto kLandWait = 1000ms;
        constexpr float kSpellDamage = 25.0F;
        // DDA-18: the next step waits until the player's ticks on the skeever have stopped for longer than a
        // lingering colour lasts, so the last step's burn neither shows up as this step's first number nor
        // lends it its colour. The 14 Nov run's frost step took a fire tick from the Firebolt's burn that way.
        constexpr auto kQuietGap = core::kElementLinger + 250ms;
        static_assert(kQuietGap > core::kElementLinger);
        constexpr auto kQuietMax = 6s;

        // how long each step's hits get to land and be drawn: a projectile's flight, the poison's 5 s, and the
        // heal, which healing sums over the small-hit window before it shows
        constexpr std::array<Clock::duration, 6> kKindWait{ 1200ms, 1800ms, 1800ms, 1800ms, 6500ms, 2500ms };
        // the step after the five damage kinds
        constexpr std::size_t kHeal = 5;
        constexpr float kHealAmount = 60.0F;
        // what each damage kind's numbers should be coloured as
        constexpr std::array<std::string_view, 5> kExpected{ "physical", "fire", "frost", "shock", "poison" };
        constexpr float kTargetDistance = 260.0F;
        constexpr float kTargetHealth = 5000.0F;
        constexpr float kPhysicalDamage = 20.0F;
        // a spell's projectile starts this far from the skeever's middle, on the player's side of it
        constexpr float kLaunchDistance = 120.0F;
        // the game takes a disabled reference off the world on a later frame
        constexpr auto kRemoveWait = 5s;
        // DDA-21: the most the cleanup waits for the player and the followers to be out of combat
        constexpr auto kCalmWait = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(st::kCalmSeconds));
        constexpr const char* kProbeFont = "DovahDamage NoSuchFont";
        constexpr std::size_t kTypeCount = static_cast<std::size_t>(core::DamageType::Healing) + 1;

        // ---- watched from the hook's and the overlay's threads -------------------------------------
        std::atomic<bool> g_watching{ false };
        std::atomic<RE::FormID> g_target{ 0 };
        std::atomic<int> g_kind{ -1 };
        // the last health-damage call from the player on the skeever, as Clock ticks since its epoch (0 = none)
        std::atomic<Clock::rep> g_lastPlayerHit{ 0 };
        struct Counts
        {
            std::atomic<std::uint32_t> hits{};
            std::atomic<std::uint32_t> queued{};
            std::atomic<std::uint32_t> numbers{};
            std::atomic<std::uint32_t> confirmed{};
            // the step's first number, the hit's own: later ones are its ticks, which may have no element
            std::atomic<int> type{ -1 };
            std::array<std::atomic<std::uint32_t>, kTypeCount> byType{};
        };
        std::array<Counts, 6> g_counts;
        std::atomic<std::uint32_t> g_onGame{ 0 };
        std::atomic<std::uint32_t> g_elsewhere{ 0 };
        std::atomic<std::uint32_t> g_drawn{ 0 };
        std::uint64_t g_preparedBefore{ 0 };
        // the first few other threads, filled without a lock (0 = free)
        std::array<std::atomic<std::uint32_t>, 4> g_otherThreads{};

        // The font probe, handed to the overlay's update and back. The run fills the inputs while the state is
        // Idle and reads the answers once it is Done; the overlay's update works on it only between Asked and
        // Done. The state's release and acquire order the rest.
        enum ProbeState : int
        {
            kProbeIdle,
            kProbeAsked,
            kProbeWorking,
            kProbeDone
        };
        std::atomic<int> g_probeState{ kProbeIdle };
        struct ProbeJob
        {
            std::array<std::string, st::kFontLanguages.size()> fonts;
            std::array<std::string, st::kFontLanguages.size()> texts;
            std::array<std::string, st::kFontLanguages.size()> answers;
            bool gone{};
        };
        ProbeJob g_probe;

        // the page's answer, which an older DovahHub may hand over off the game thread
        std::mutex g_pageLock;
        std::optional<nlohmann::json> g_page;

        // ---- the run, on the game thread only ------------------------------------------------------
        enum class Phase
        {
            WaitWorld,
            Begin,
            WaitUnpaused,
            Spawn,
            WaitTarget,
            Kind,
            KindWait,
            Quiet,
            Settle,
            Hits,
            Fonts,
            FontsWait,
            Api,
            Settings,
            Cleanup,
            CleanupWait,
            Done
        };

        struct Run
        {
            bool active{};
            bool fromHub{};
            bool hubWasOpen{};
            bool outOfTime{};
            std::string runId;
            Clock::time_point started{};
            Clock::time_point until{};
            Phase phase{ Phase::WaitWorld };
            st::Report report;
            std::optional<core::Config> saved;
            RE::ObjectRefHandle target;
            RE::FormID targetId{};
            std::size_t kind{};
            Clock::time_point kindSent{};      // when this step's hit went out
            bool kindChecked{};                // whether kLandWait has been checked for this step
            std::array<bool, 6> sent{};        // the steps that sent the spell's hit themselves (DDA-19)
            Clock::time_point quietFrom{};     // when the wait for the last step's ticks began
            std::string hitsFail;   // when set, every hit step fails with it
            std::string hitsSkip;   // when set, every hit step is skipped with it
            std::uint32_t totalsBefore{};
            LastHitStats lastHitsBefore{};
            std::uint64_t saveBefore{};
            // the overlay's part, done in its own frame update
            bool fontsAsked{};
            bool fontsDone{};
            std::array<std::string, st::kFontLanguages.size()> fontAnswers;
            std::array<std::u32string, st::kFontLanguages.size()> fontCharacters;
            bool fontsRan{};
            bool probeGone{};
            // the Settings page
            int settingsStage{};
            Clock::time_point nextPush{};
            nlohmann::json pageReport;
            // the cleanup step, finished once the skeever is off the world or kRemoveWait has passed
            std::vector<std::string> cleanupDone;
            std::vector<std::string> cleanupProblems;
            // DDA-21: the skeever starts no fight, and the run leaves none
            bool fightingBefore{};            // the player was in combat when the skeever was placed
            bool fightOn{};                   // a fight on the skeever was found at the last check
            std::uint32_t fights{};           // fights on the skeever the test found and ended
            std::vector<RE::FormID> drawnIn;  // anyone else the test drew into one, each stopped
            // Anyone seen in a fight with something other than the skeever since it was placed, and of those, who
            // turned on the skeever: already fighting nearby, so not the test's doing (14 Nov 15:03)
            std::vector<RE::FormID> busyElsewhere;
            std::vector<RE::FormID> nearby;
            std::uint32_t nearbyFights{};
            Clock::time_point cleanupStarted{};
        };
        Run g_run;

        [[nodiscard]] double Seconds(Clock::duration duration) noexcept
        {
            return std::chrono::duration<double>(duration).count();
        }

        [[nodiscard]] RE::Actor* Target()
        {
            const auto reference = g_run.target.get();
            return reference ? reference->As<RE::Actor>() : nullptr;
        }

        void Add(const st::Step& step)
        {
            const auto line = g_run.report.Add(step.step, step.result, step.detail);
            if (line.empty()) return;
            SKSE::log::info("{}", line);
            if (g_run.fromHub) hub::ReportSelfTestStep(st::Report::Json(g_run.report.Steps().back()));
        }

        void Add(std::string_view step, st::Result result, std::string_view detail)
        {
            Add(st::Step{ std::string(step), result, std::string(detail) });
        }

        void Go(Phase phase, Clock::duration wait = 0ms)
        {
            g_run.phase = phase;
            g_run.until = Clock::now() + wait;
        }

        [[nodiscard]] bool Waited() noexcept { return Clock::now() >= g_run.until; }

        [[nodiscard]] const DOVAHDAMAGE_API::DovahDamageApi2* Api()
        {
            return static_cast<const DOVAHDAMAGE_API::DovahDamageApi2*>(DovahDamage_RequestApi(DOVAHDAMAGE_API::kApiVersion2));
        }

        void ReadTotals(std::uint32_t& totals, std::uint64_t& save)
        {
            const auto* api = Api();
            if (!api) return;
            DOVAHDAMAGE_API::Totals t{};
            t.size = sizeof(t);
            if (api->GetTotals(&t) == DOVAHDAMAGE_API::Result::Ok) totals = t.hits;
            DOVAHDAMAGE_API::SaveTotals s{};
            s.size = sizeof(s);
            if (api->GetSaveTotals(&s) == DOVAHDAMAGE_API::Result::Ok) save = s.hits;
        }

        [[nodiscard]] std::string_view TypeName(int type) noexcept
        {
            switch (static_cast<core::DamageType>(type)) {
            case core::DamageType::Physical: return "physical";
            case core::DamageType::Fire: return "fire";
            case core::DamageType::Frost: return "frost";
            case core::DamageType::Shock: return "shock";
            case core::DamageType::Poison: return "poison";
            case core::DamageType::Healing: return "healing";
            default: return type < 0 ? "nothing (none queued)" : "unknown";
            }
        }

        // ---- no fight (DDA-21) -----------------------------------------------------------------------

        // information only: what the game says of the skeever and the player now
        void LogHostility(RE::Actor* actor, std::string_view what)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            SKSE::log::info("DovahDamage: self-test target {}; hostile to the player: {} (information, not a verdict){}", what,
                            player && actor->IsHostileToActor(player) ? "yes" : "no",
                            g_run.fightingBefore ? "; the player was in combat before it was placed" : "");
        }

        // EncSkeever's factions make it everyone's enemy. With its AI off it never fought back, but the
        // followers went for it, the player was in a fight, and DovahFollowerControl's assist joined it (14 Nov
        // 05:54:18). The modules tested after DovahDamage then started mid-fight. Out of every faction,
        // unaggressive and helping no one, it's no one's enemy by faction. The game still read it as hostile to
        // the player in 0.4.13's run, so that's logged, not judged: the test answers for no one else being drawn
        // into a fight, and the 0.4.13 run drew no one in. No game assets: the factions are the skeever's own,
        // taken off this one reference.
        void MakeNeutral(RE::Actor* actor, std::string_view when)
        {
            std::vector<RE::TESFaction*> factions;
            actor->VisitFactions([&](RE::TESFaction* faction, std::int8_t rank) {
                if (faction && rank >= 0 && std::ranges::find(factions, faction) == factions.end()) factions.push_back(faction);
                return false;
            });
            for (auto* faction : factions) actor->RemoveFromFaction(faction);
            auto* values = actor->AsActorValueOwner();
            values->SetBaseActorValue(RE::ActorValue::kAggression, 0.0F);
            values->SetBaseActorValue(RE::ActorValue::kAssistance, 0.0F);
            if (auto* lists = RE::ProcessLists::GetSingleton()) lists->ClearCachedFactionFightReactions();
            LogHostility(actor, std::format("made neutral {}: taken out of {} factions, aggression 0, assistance 0", when, factions.size()));
        }

        // whether actor's combat is aimed at the reference `target` (a FormID)
        [[nodiscard]] bool Targets(RE::Actor* actor, RE::FormID target)
        {
            const auto current = actor->GetActorRuntimeData().currentCombatTarget.get();
            if (current && current->GetFormID() == target) return true;
            if (const auto* controller = actor->GetActorRuntimeData().combatController) {
                const auto aimed = controller->targetHandle.get();
                if (aimed && aimed->GetFormID() == target) return true;
            }
            return false;
        }

        // the FormID of whatever actor's combat is aimed at, 0 for none
        [[nodiscard]] RE::FormID CombatTargetOf(RE::Actor* actor)
        {
            if (const auto current = actor->GetActorRuntimeData().currentCombatTarget.get()) return current->GetFormID();
            if (const auto* controller = actor->GetActorRuntimeData().combatController) {
                if (const auto aimed = controller->targetHandle.get()) return aimed->GetFormID();
            }
            return 0;
        }

        // whether actor's combat group (the player's has one) has `target` among its foes
        [[nodiscard]] bool GroupTargets(RE::Actor* actor, RE::FormID target)
        {
            const auto* group = actor->GetCombatGroup();
            if (!group) return false;
            for (const auto& foe : group->targets) {
                const auto enemy = foe.targetHandle.get();
                if (enemy && enemy->GetFormID() == target) return true;
            }
            return false;
        }

        // the first few fights on the skeever get a log line each; the rest are only counted
        constexpr std::uint32_t kFightLogs = 10;

        // Ends every fight on the test's skeever: whoever aims at it is stopped, the skeever's own combat too, and
        // the game's alarm on it. A real spell hit puts the player's side and the skeever in combat for a moment
        // (0.4.13's run: 27 ms after the Firebolt's hit), so those are counted, not judged. Anyone else in one
        // either was already fighting something else since the skeever was placed (g_run.nearby: a fight nearby,
        // not the test's) or was drawn in by the test (g_run.drawnIn). Each goes once into its list, with a log
        // line. A fight whose only sides are actors already fighting nearby counts as theirs, not the test's.
        // True when any fight was found.
        bool EndFightsOnSkeever()
        {
            const auto id = g_run.targetId;
            if (!id) return false;
            auto* lists = RE::ProcessLists::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* skeever = Target();
            std::string who;
            const auto add = [&](std::string_view part) {
                if (!who.empty()) who += ", ";
                who += part;
            };
            const auto listed = [](const std::vector<RE::FormID>& list, RE::FormID form) { return std::ranges::find(list, form) != list.end(); };
            bool ours = false;    // the player's side, or someone the test drew in
            bool theirs = false;  // someone already fighting nearby
            if (lists) {
                for (const auto& handle : lists->highActorHandles) {
                    const auto actor = handle.get();
                    if (!actor || actor.get() == player || actor->GetFormID() == id) continue;
                    const auto other = actor->GetFormID();
                    if (!Targets(actor.get(), id)) {
                        // in a fight of its own: if it turns on the skeever later, that's not the test's doing
                        const auto foe = actor->IsInCombat() ? CombatTargetOf(actor.get()) : 0;
                        if (foe != 0 && foe != id && !listed(g_run.busyElsewhere, other)) g_run.busyElsewhere.push_back(other);
                        continue;
                    }
                    actor->StopCombat();
                    if (listed(g_run.busyElsewhere, other) && !listed(g_run.drawnIn, other)) {
                        theirs = true;
                        add(std::format("{:08X}, fighting nearby", other));
                        if (!listed(g_run.nearby, other)) {
                            g_run.nearby.push_back(other);
                            SKSE::log::info("DovahDamage: self-test found {:08X}, already in a fight nearby (not the test's), turned on the skeever "
                                            "{:08X}; stopped its combat",
                                            other, id);
                        }
                        continue;
                    }
                    ours = true;
                    add(std::format("{:08X}", other));
                    if (!listed(g_run.drawnIn, other)) {
                        g_run.drawnIn.push_back(other);
                        SKSE::log::info("DovahDamage: self-test found {:08X} drawn into a fight with the skeever {:08X}; stopped its combat", other, id);
                    }
                }
            }
            if (player && GroupTargets(player, id)) {
                ours = true;
                add("the player's side");
            }
            if (skeever && !skeever->IsDisabled() && skeever->IsInCombat()) {
                skeever->StopCombat();
                add("the skeever's own");
            }
            const bool any = !who.empty();
            // the skeever's own combat alone is the test's (a spell hit); beside someone fighting nearby, it's theirs
            if (any && !ours) ours = !theirs;
            if (any && lists && skeever) lists->StopCombatAndAlarmOnActor(skeever, false);
            if (any && !g_run.fightOn) {
                auto& count = ours ? g_run.fights : g_run.nearbyFights;
                ++count;
                if (g_run.fights + g_run.nearbyFights <= kFightLogs) {
                    SKSE::log::info("DovahDamage: self-test ended {} {} on the skeever {:08X} ({}){}", ours ? "fight" : "nearby fight", count, id,
                                    who, g_run.fights + g_run.nearbyFights == kFightLogs ? "; later ones are counted, not logged" : "");
                }
            }
            g_run.fightOn = any;
            return any;
        }

        struct PartyCombat
        {
            bool player{};
            std::uint32_t followers{};
        };

        // the player, and the followers loaded near them, in combat now
        [[nodiscard]] PartyCombat PartyInCombat()
        {
            PartyCombat state;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return state;
            state.player = player->IsInCombat();
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                for (const auto& handle : lists->highActorHandles) {
                    const auto actor = handle.get();
                    if (actor && actor.get() != player && actor->IsPlayerTeammate() && !actor->IsDead() && actor->IsInCombat()) ++state.followers;
                }
            }
            return state;
        }

        // ---- phases --------------------------------------------------------------------------------

        void Begin()
        {
            auto& capture = CombatCapture::GetSingleton();
            auto saved = capture.GetConfig();
            saved.selfTest = false;
            g_run.saved = saved;
            // numbers on, the player's hits shown, one number per hit
            auto test = saved;
            test.enabled = true;
            test.showPlayerDamage = true;
            test.aggregation = core::AggregationMode::Off;
            test.maxNumbersPerActor = 16;
            test.maxActiveNumbers = 64;
            // the parts DDA-16 added, on for the run
            test.showHealing = true;
            test.minimumHealing = 5.0F;
            test.showElementalDamage = true;
            test.showCriticalLabels = true;
            capture.ApplyConfig(test);
            g_run.lastHitsBefore = capture.GetLastHitStats();
            ReadTotals(g_run.totalsBefore, g_run.saveBefore);
            for (auto& count : g_counts) {
                count.hits = 0;
                count.queued = 0;
                count.numbers = 0;
                count.confirmed = 0;
                count.type = -1;
                for (auto& seen : count.byType) seen = 0;
            }
            g_lastPlayerHit = 0;
            g_onGame = 0;
            g_elsewhere = 0;
            g_drawn = 0;
            g_preparedBefore = Renderer::GetSingleton().Prepared();
            for (auto& thread : g_otherThreads) thread = 0;
            g_watching = true;
            // the hits need the game running, so DovahHub's page goes while they land
            if (g_run.fromHub && hub::IsOpen() && hub::CanClose()) hub::Close();
            Go(Phase::WaitUnpaused, 20s);
        }

        void WaitWorld()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* ui = RE::UI::GetSingleton();
            const bool ready = player && player->Is3DLoaded() && player->GetParentCell() && ui &&
                               !ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME);
            if (ready) {
                // let the load settle
                Go(Phase::Begin, 3s);
                return;
            }
            if (Waited()) {
                g_run.hitsSkip = "the player wasn't in the world 60 s after the start";
                Go(Phase::Begin);
            }
        }

        void WaitUnpaused()
        {
            auto* ui = RE::UI::GetSingleton();
            if (!g_run.hitsSkip.empty()) {
                Go(Phase::Hits);
                return;
            }
            if (ui && !ui->GameIsPaused() && !ui->IsMenuOpen(RE::MapMenu::MENU_NAME)) {
                Go(Phase::Spawn);
                return;
            }
            if (Waited()) {
                g_run.hitsSkip = "the game stayed paused for 20 s (a menu was open), so nothing could be hit";
                Go(Phase::Hits);
            }
        }

        void Spawn()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* base = RE::TESForm::LookupByID<RE::TESNPC>(kSkeever);
            if (!player || !base) {
                g_run.hitsFail = "EncSkeever (Skyrim.esm 0x23AB7) isn't in the load order";
                Go(Phase::Hits);
                return;
            }
            g_run.fightingBefore = player->IsInCombat();
            const auto placed = player->PlaceObjectAtMe(base, false);
            auto* actor = placed ? placed->As<RE::Actor>() : nullptr;
            if (!actor) {
                g_run.hitsFail = "the skeever couldn't be placed";
                Go(Phase::Hits);
                return;
            }
            // before anything can see it, so it starts no fight
            MakeNeutral(actor, "as it was placed");
            const float angle = player->GetAngleZ();
            auto position = player->GetPosition();
            position.x += std::sin(angle) * kTargetDistance;
            position.y += std::cos(angle) * kTargetDistance;
            placed->SetPosition(position);
            g_run.target = placed->GetHandle();
            g_run.targetId = placed->GetFormID();
            g_target = g_run.targetId;
            SKSE::log::info("DovahDamage: self-test target {:08X} placed {:.0f} units in front of the player", g_run.targetId, kTargetDistance);
            Go(Phase::WaitTarget, 8s);
        }

        void WaitTarget()
        {
            auto* actor = Target();
            if (actor && actor->Is3DLoaded()) {
                // it stands still and doesn't fight back, and lives through every hit
                actor->EnableAI(false);
                // again once loaded, in case loading put back what placing took off (DDA-21)
                MakeNeutral(actor, "again once loaded");
                actor->AsActorValueOwner()->SetBaseActorValue(RE::ActorValue::kHealth, kTargetHealth);
                SKSE::log::info("DovahDamage: self-test target ready, health {:.0f}", actor->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth));
                g_run.kind = 0;
                Go(Phase::Kind);
                return;
            }
            if (Waited()) {
                g_run.hitsFail = "the skeever didn't load in 8 s";
                Go(Phase::Hits);
            }
        }

        // A spell's projectile, aimed at the skeever. The player's own caster fires an aimed spell where the
        // player is looking, not at the reference it's handed: in both 13 Nov runs the test's spells flew over the
        // skeever, into nothing outdoors and into a passer-by in town, so no spell step ever saw a hit. The
        // projectile starts just in front of the skeever, level with its middle and pointing at it, with the player
        // as its shooter, so the hit takes the game's own path: a hit event naming the spell, then the health-damage
        // call with the player as attacker. False when the spell has no projectile or the game made none.
        bool LaunchAt(RE::PlayerCharacter* player, RE::Actor* target, RE::SpellItem* spell)
        {
            const auto* effect = spell->GetAVEffect();
            if (!effect || !effect->data.projectileBase) return false;
            const auto feet = target->GetPosition();
            const float height = (std::max)(target->GetBoundMax().z - target->GetBoundMin().z, 20.0F);
            const RE::NiPoint3 middle{ feet.x, feet.y, feet.z + height * 0.5F };
            // towards the player, so nothing behind the skeever is in the way
            const auto from = player->GetPosition();
            float dx = from.x - middle.x;
            float dy = from.y - middle.y;
            float length = std::sqrt(dx * dx + dy * dy);
            if (length < 1.0F) {
                const float angle = player->GetAngleZ();
                dx = -std::sin(angle);
                dy = -std::cos(angle);
                length = 1.0F;
            }
            const RE::NiPoint3 origin{ middle.x + dx / length * kLaunchDistance, middle.y + dy / length * kLaunchDistance, middle.z };
            // level (x 0), so the pitch's sign can't send it into the ground; heading as Spawn's: x by sin, y by cos
            const RE::Projectile::ProjectileRot angles{ 0.0F, std::atan2(middle.x - origin.x, middle.y - origin.y) };
            RE::Projectile::LaunchData data(player, origin, angles, spell);
            data.desiredTarget = target;
            data.castingSource = RE::MagicSystem::CastingSource::kInstant;
            RE::ProjectileHandle handle{};
            RE::Projectile::Launch(&handle, data);
            return static_cast<bool>(handle);
        }

        void HitOnce()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* actor = Target();
            const auto kind = g_run.kind;
            g_kind = static_cast<int>(kind);
            g_run.kindSent = Clock::now();
            g_run.kindChecked = false;
            if (!player || !actor) return;
            const float before = actor->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
            if (kind == kHeal) {
                // health given back, as a potion or a spell would: the healing watch should show it
                // ActorValueOwner's slot 06, which CommonLib b93280e named RestoreActorValue and 8b032fa ModActorValue
                actor->AsActorValueOwner()->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, kHealAmount);
                SKSE::log::info("DovahDamage: self-test heal sent, target health {:.0f} before, {:.0f} after", before,
                                actor->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth));
                return;
            }
            if (kind == 0) {
                // A swing can't be made from here, so the two calls a swing makes are: the hit event with the
                // weapon and no projectile, then the game's health-damage call with the player as attacker.
                const RE::TESHitEvent hit(actor, player, kIronSword, 0, RE::TESHitEvent::Flag::kNone);
                if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) events->SendEvent(&hit);
                actor->HandleHealthDamage(player, -kPhysicalDamage);
            } else {
                auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(kSpells[kind]);
                if (!spell) {
                    SKSE::log::warn("DovahDamage: self-test {}: spell {:08X} is missing", st::kKinds[kind], kSpells[kind]);
                    return;
                }
                if (!LaunchAt(player, actor, spell)) {
                    // the old way, which only lands when the player happens to look at the skeever
                    auto* caster = player->GetMagicCaster(RE::MagicSystem::CastingSource::kInstant);
                    SKSE::log::warn("DovahDamage: self-test {}: no projectile launched for {:08X}; cast from the player's own caster instead{}",
                                    st::kKinds[kind], kSpells[kind], caster ? "" : ", which is missing");
                    if (!caster) return;
                    caster->CastSpellImmediate(spell, false, actor, 1.0F, false, 0.0F, player);
                }
            }
            SKSE::log::info("DovahDamage: self-test {} hit sent, target health {:.0f} before", st::kKinds[kind], before);
        }

        // DDA-19: the spell's hit as its projectile would have made it, the way the physical step makes a swing's:
        // the hit event naming the spell and its projectile, then the game's health-damage call with the player as
        // attacker. It tests what DovahDamage does with a spell hit, not the game's projectile flight.
        void SendSpellHit(std::size_t kind)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* actor = Target();
            auto* spell = kind < kSpells.size() ? RE::TESForm::LookupByID<RE::SpellItem>(kSpells[kind]) : nullptr;
            if (!player || !actor || !spell) return;
            const auto* effect = spell->GetAVEffect();
            const RE::FormID projectile = effect && effect->data.projectileBase ? effect->data.projectileBase->GetFormID() : 0;
            const RE::TESHitEvent hit(actor, player, spell->GetFormID(), projectile, RE::TESHitEvent::Flag::kNone);
            if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) events->SendEvent(&hit);
            actor->HandleHealthDamage(player, -kSpellDamage);
            g_run.sent[kind] = true;
            SKSE::log::info("DovahDamage: self-test {}: the {:08X} projectile hadn't hit the skeever after {} ms; sent the spell's hit event "
                            "and health-damage call instead, as the physical step does",
                            st::kKinds[kind], projectile, std::chrono::duration_cast<std::chrono::milliseconds>(kLandWait).count());
        }

        // in KindWait: true when it sent the step's hit itself and is waiting again for its number
        bool SendIfMissed()
        {
            const auto kind = g_run.kind;
            if (kind == 0 || kind >= kSpells.size() || g_run.kindChecked) return false;
            if (Clock::now() - g_run.kindSent < kLandWait) return false;
            g_run.kindChecked = true;
            if (g_counts[kind].hits.load() > 0) return false;
            SendSpellHit(kind);
            Go(Phase::KindWait, 1500ms);
            return true;
        }

        // true once the player's ticks on the skeever have stopped for kQuietGap
        [[nodiscard]] bool SkeeverQuiet() noexcept
        {
            const auto last = g_lastPlayerHit.load();
            return last == 0 || Clock::now() - Clock::time_point(Clock::duration(last)) >= kQuietGap;
        }

        void ReportHits()
        {
            st::KindCount total;
            for (std::size_t kind = 0; kind < kExpected.size(); ++kind) {
                const auto step = std::format("hit-{}", st::kKinds[kind]);
                if (!g_run.hitsSkip.empty()) {
                    Add(step, st::Result::Skip, g_run.hitsSkip);
                    continue;
                }
                if (!g_run.hitsFail.empty()) {
                    Add(step, st::Result::Fail, g_run.hitsFail);
                    continue;
                }
                const auto& counts = g_counts[kind];
                const st::KindCount count{ counts.hits, counts.queued, counts.numbers, counts.confirmed, g_run.sent[kind] };
                std::string mix;
                for (std::size_t type = 0; type < kTypeCount; ++type) {
                    if (const auto seen = counts.byType[type].load()) {
                        mix += std::format("{}{} {}", mix.empty() ? "" : ", ", TypeName(static_cast<int>(type)), seen);
                    }
                }
                SKSE::log::info("DovahDamage: self-test {}: the player's numbers on the skeever, first {}; all: {}", st::kKinds[kind],
                                TypeName(counts.type), mix.empty() ? "none" : mix);
                total.hits += count.hits;
                total.queued += count.queued;
                total.numbers += count.numbers;
                total.confirmed += count.confirmed;
                Add(st::HitVerdict(st::kKinds[kind], count, TypeName(counts.type), kExpected[kind]));
            }
            if (!g_run.hitsSkip.empty()) {
                Add("hit-critical", st::Result::Skip, g_run.hitsSkip);
                Add("heal", st::Result::Skip, g_run.hitsSkip);
            } else if (!g_run.hitsFail.empty()) {
                Add("hit-critical", st::Result::Fail, g_run.hitsFail);
                Add("heal", st::Result::Fail, g_run.hitsFail);
            } else {
                const auto now = CombatCapture::GetSingleton().GetLastHitStats();
                const auto& before = g_run.lastHitsBefore;
                Add(st::CritVerdict({ now.weaponHits - before.weaponHits, now.read - before.read, now.matched - before.matched,
                                      now.critical - before.critical }));
                const auto& heal = g_counts[kHeal];
                Add(st::HealVerdict({ heal.hits, heal.queued, heal.numbers, heal.confirmed }, TypeName(heal.type)));
            }
            if (!g_run.hitsSkip.empty()) {
                Add("numbers", st::Result::Skip, g_run.hitsSkip);
            } else if (!g_run.hitsFail.empty()) {
                Add("numbers", st::Result::Fail, g_run.hitsFail);
            } else {
                Add(st::NumbersVerdict(total));
            }

            st::FrameCount frames;
            frames.gameThread = game_thread::Id();
            frames.onGameThread = g_onGame;
            frames.elsewhere = g_elsewhere;
            frames.drawn = g_drawn;
            frames.prepared = static_cast<std::uint32_t>(Renderer::GetSingleton().Prepared() - g_preparedBefore);
            for (const auto& thread : g_otherThreads) {
                if (const auto id = thread.load()) frames.otherThreads.push_back(id);
            }
            Add(st::ThreadVerdict(frames));
        }

        // game thread: the label text and fonts go to the overlay's next drawn frame
        void AskProbe()
        {
            g_run.fontsAsked = true;
            auto idle = static_cast<int>(kProbeIdle);
            const auto done = static_cast<int>(kProbeDone);
            // a probe answered after an earlier run gave up on it
            if (g_probeState.load(std::memory_order_acquire) == done) g_probeState.store(kProbeIdle, std::memory_order_release);
            if (g_probeState.load(std::memory_order_acquire) != idle) return;
            for (std::size_t i = 0; i < st::kFontLanguages.size(); ++i) {
                const auto language = core::ParseLanguage(st::kFontLanguages[i]);
                g_run.fontCharacters[i] = st::LabelCharacters(core::TextJson(language, "label."));
                g_probe.fonts[i] = std::string(core::LabelFont(language));
                g_probe.texts[i] = st::Utf8(g_run.fontCharacters[i]);
                g_probe.answers[i].clear();
            }
            g_probe.gone = false;
            g_probeState.compare_exchange_strong(idle, kProbeAsked, std::memory_order_acq_rel);
        }

        // game thread: true once the overlay has answered; the answers are copied into the run and logged
        bool TakeProbe()
        {
            if (g_run.fontsDone) return true;
            if (g_probeState.load(std::memory_order_acquire) != kProbeDone) return false;
            for (std::size_t i = 0; i < st::kFontLanguages.size(); ++i) {
                g_run.fontAnswers[i] = g_probe.answers[i];
                SKSE::log::info("DovahDamage: self-test font {} ({}): {} characters, answer {}", st::kFontLanguages[i], g_probe.fonts[i],
                                g_run.fontCharacters[i].size(), g_run.fontAnswers[i].substr(0, 400));
            }
            g_run.probeGone = g_probe.gone;
            g_run.fontsRan = true;
            g_run.fontsDone = true;
            g_probeState.store(kProbeIdle, std::memory_order_release);
            return true;
        }

        void ReportFonts()
        {
            for (std::size_t i = 0; i < st::kFontLanguages.size(); ++i) {
                const auto code = st::kFontLanguages[i];
                const auto language = core::ParseLanguage(code);
                const auto font = core::LabelFont(language);
                if (!g_run.fontsDone) {
                    Add(std::format("font-{}", code), st::Result::Fail, "the overlay had no update in 5 s, so nothing was drawn");
                    continue;
                }
                Add(st::GlyphVerdict(code, font, g_run.fontCharacters[i], g_run.fontAnswers[i]));
            }
        }

        void CheckApi()
        {
            std::uint32_t testHits = 0;
            for (const auto& count : g_counts) testHits += count.hits;
            st::ApiCheck check;
            const auto* api = Api();
            check.found = api != nullptr;
            if (api && g_run.targetId) {
                DOVAHDAMAGE_API::ActorStats stats{};
                stats.size = sizeof(stats);
                if (api->GetActor(g_run.targetId, &stats) == DOVAHDAMAGE_API::Result::Ok) {
                    check.actorFound = true;
                    check.hitsTaken = stats.hitsTaken;
                    check.taken = stats.taken;
                }
                std::uint32_t totals = g_run.totalsBefore;
                std::uint64_t save = g_run.saveBefore;
                ReadTotals(totals, save);
                check.totalsGained = totals - g_run.totalsBefore;
                check.saveHitsGained = save - g_run.saveBefore;
            }
            if (!g_run.hitsSkip.empty()) {
                Add("api", st::Result::Skip, "no test fight: " + g_run.hitsSkip);
            } else {
                Add(st::ApiVerdict(check, testHits));
            }
        }

        void Settings()
        {
            const auto now = Clock::now();
            switch (g_run.settingsStage) {
            case 0: {
                if (!hub::Found()) {
                    Add("settings", st::Result::Skip, "DovahHub isn't installed");
                    Go(Phase::Cleanup);
                    return;
                }
                if (!hub::Registered()) {
                    Add("settings", st::Result::Skip, "DovahHub found, but the DovahDamage tab isn't registered");
                    Go(Phase::Cleanup);
                    return;
                }
                {
                    const std::scoped_lock lock(g_pageLock);
                    g_page.reset();
                }
                const auto opened = hub::OpenTab("damage");
                if (opened != 0) {
                    Add("settings", st::Result::Fail, std::format("DovahHub's OpenTab(\"damage\") answered {}", opened));
                    Go(Phase::Cleanup);
                    return;
                }
                g_run.settingsStage = 1;
                g_run.until = now + 10s;
                return;
            }
            case 1:
                if (hub::IsOpen()) {
                    g_run.settingsStage = 2;
                    g_run.nextPush = now;
                    g_run.until = now + 20s;
                } else if (Waited()) {
                    Add("settings", st::Result::Fail, "DovahHub didn't open within 10 s");
                    Go(Phase::Cleanup);
                }
                return;
            case 2: {
                std::optional<nlohmann::json> page;
                {
                    const std::scoped_lock lock(g_pageLock);
                    page = g_page;
                }
                if (page) {
                    g_run.pageReport = *page;
                    if (hub::CanClose()) hub::Close();
                    g_run.settingsStage = 3;
                    g_run.until = now + 5s;
                    return;
                }
                if (now >= g_run.nextPush) {
                    // the page only gets it once its view exists, so it's sent until it answers
                    hub::Push(R"({"selfTest":"settings"})");
                    g_run.nextPush = now + 2s;
                }
                if (Waited()) {
                    if (hub::CanClose()) hub::Close();
                    Add("settings", st::Result::Fail, "the DovahDamage tab didn't answer in 20 s");
                    Go(Phase::Cleanup);
                }
                return;
            }
            default: {
                const bool hubClosed = !hub::IsOpen();
                if (!hubClosed && !Waited()) return;
                const auto& page = g_run.pageReport;
                if (page.contains("error")) {
                    Add("settings", st::Result::Fail, std::format("the page said: {}", page.value("error", std::string())));
                    Go(Phase::Cleanup);
                    return;
                }
                const auto sections = page.value("sections", 0);
                const auto rows = page.value("rows", 0);
                const auto controls = page.value("controls", 0);
                const bool pageClosed = page.value("closed", false);
                const auto expected = static_cast<int>(core::OptionCount());
                const auto detail = std::format("{} groups, {} settings with {} controls (expected 6 and {}); the page {}; DovahHub {}",
                                                sections, rows, controls, expected, pageClosed ? "closed" : "stayed open",
                                                hubClosed ? "closed" : (hub::CanClose() ? "didn't close in 5 s" : "left open (older than 0.95)"));
                const bool ok = sections == 6 && rows == expected && controls == expected && pageClosed && (hubClosed || !hub::CanClose());
                Add("settings", ok ? st::Result::Pass : st::Result::Fail, detail);
                Go(Phase::Cleanup);
                return;
            }
            }
        }

        [[nodiscard]] bool TargetGone()
        {
            const auto* actor = Target();
            return !actor || actor->IsDisabled() || actor->IsDeleted();
        }

        // The settings and the font probe are put back here; the skeever is disabled here and read back in
        // CleanupWait, since the game finishes a disable on a later frame (read in the same frame, both 13 Nov
        // runs called it "still enabled").
        void Cleanup()
        {
            g_watching = false;
            g_kind = -1;
            auto& done = g_run.cleanupDone;
            auto& problems = g_run.cleanupProblems;
            done.clear();
            problems.clear();
            g_run.cleanupStarted = Clock::now();
            if (auto* actor = Target(); actor && !TargetGone()) {
                // DDA-21: every fight on it ends before it goes, so no one is left fighting a removed skeever
                LogHostility(actor, "at cleanup");
                EndFightsOnSkeever();
                if (auto* lists = RE::ProcessLists::GetSingleton()) lists->StopCombatAndAlarmOnActor(actor, false);
                actor->Disable();
                actor->SetDelete(true);
            }
            g_target = 0;
            if (g_run.saved) {
                auto& capture = CombatCapture::GetSingleton();
                capture.ApplyConfig(*g_run.saved);
                if (core::OptionsSchema(capture.GetConfig()) == core::OptionsSchema(*g_run.saved)) {
                    done.push_back("settings put back");
                } else {
                    problems.push_back("the settings differ from before the test");
                }
            }
            Renderer::GetSingleton().RequestClear();
            if (g_run.fontsRan) {
                if (g_run.probeGone) {
                    done.push_back("font probe removed");
                } else {
                    problems.push_back("the font probe is still in the movie");
                }
            }
            Go(Phase::CleanupWait, kRemoveWait);
        }

        // Also waits, at most kCalmWait from the cleanup's start, until the player and the followers are out of
        // combat (DDA-21), ending any fight still on the skeever each frame while its reference lasts.
        void CleanupWait()
        {
            const bool gone = TargetGone();
            const bool onSkeever = EndFightsOnSkeever();
            const auto party = PartyInCombat();
            // with no skeever placed, the test started no fight and has none to wait out
            const bool calm = !g_run.targetId || (!onSkeever && !party.player && party.followers == 0);
            const auto waited = Clock::now() - g_run.cleanupStarted;
            if ((!gone && !Waited()) || (!calm && waited < kCalmWait)) return;
            auto& done = g_run.cleanupDone;
            auto& problems = g_run.cleanupProblems;
            st::CombatCount combat;
            combat.fights = g_run.fights;
            combat.drawnIn = static_cast<std::uint32_t>(g_run.drawnIn.size());
            combat.nearby = static_cast<std::uint32_t>(g_run.nearby.size());
            if (g_run.nearbyFights > 0) {
                SKSE::log::info("DovahDamage: self-test ended {} fights on the skeever started by actors already fighting nearby (not the test's)",
                                g_run.nearbyFights);
            }
            combat.stillOnSkeever = onSkeever;
            combat.playerFighting = party.player;
            combat.followersFighting = party.followers;
            combat.fightingBefore = g_run.fightingBefore;
            combat.waitedMs = std::chrono::duration_cast<std::chrono::milliseconds>(waited).count();
            const auto fight = st::CombatCleanup(combat);
            if (g_run.targetId && combat.waitedMs >= 100) {
                SKSE::log::info("DovahDamage: self-test cleanup waited {} ms for the player and followers to be out of combat{}", combat.waitedMs,
                                calm ? "" : " (they weren't; going on)");
            }
            if (g_run.targetId) {
                if (gone) {
                    done.push_back("skeever removed");
                } else {
                    auto* ui = RE::UI::GetSingleton();
                    problems.push_back(std::format("the skeever is still enabled {} s after it was disabled{}",
                                                   std::chrono::duration_cast<std::chrono::seconds>(kRemoveWait).count(),
                                                   ui && ui->GameIsPaused() ? " (the game is paused)" : ""));
                }
            }
            std::uint32_t hits = 0;
            for (const auto& count : g_counts) hits += count.hits;
            if (g_run.targetId) {
                if (!fight.done.empty()) done.push_back(fight.done);
                problems.insert(problems.end(), fight.problems.begin(), fight.problems.end());
            }
            const auto line = st::CleanupDetail(problems, done, g_run.targetId ? fight.note : std::string(), hits);
            if (line.full != line.shown || line.full.size() > st::kDetailLimit) {
                SKSE::log::info("DovahDamage: self-test cleanup in full: {}", line.full);
            }
            const auto& detail = line.shown;
            Add("cleanup", problems.empty() ? st::Result::Pass : st::Result::Fail, detail);
            // DovahHub's run goes back to Diagnostics
            if (g_run.fromHub && g_run.hubWasOpen) hub::OpenTab("settings");
            Go(Phase::Done);
        }

        void Finish()
        {
            for (const auto step : g_run.report.Missing()) {
                Add(step, st::Result::Fail, g_run.outOfTime ? "not reached: the test ran out of time" : "not reached");
            }
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - g_run.started).count();
            SKSE::log::info("{}", g_run.report.DoneLine(ms));
            if (g_run.fromHub) hub::FinishSelfTest();
            g_run.active = false;
        }

        void Tick()
        {
            if (!g_run.active) return;
            const bool completed = core::RunGuarded([] {
                if (g_run.phase < Phase::Cleanup && Seconds(Clock::now() - g_run.started) > st::kBudgetSeconds) {
                    g_run.outOfTime = true;
                    SKSE::log::warn("DovahDamage: self-test out of time in phase {}", static_cast<int>(g_run.phase));
                    if (g_run.phase == Phase::Settings && hub::CanClose()) hub::Close();
                    Go(Phase::Cleanup);
                }
                // DDA-21: any fight on the skeever is ended as soon as it's seen; the cleanup fails if anyone besides
                // the player and the skeever was drawn into one
                if (g_run.phase >= Phase::WaitTarget && g_run.phase < Phase::Cleanup && g_run.targetId && !TargetGone()) {
                    EndFightsOnSkeever();
                }
                switch (g_run.phase) {
                case Phase::WaitWorld: WaitWorld(); break;
                case Phase::Begin:
                    if (Waited()) Begin();
                    break;
                case Phase::WaitUnpaused: WaitUnpaused(); break;
                case Phase::Spawn: Spawn(); break;
                case Phase::WaitTarget: WaitTarget(); break;
                case Phase::Kind:
                    HitOnce();
                    Go(Phase::KindWait, kKindWait[g_run.kind]);
                    break;
                case Phase::KindWait:
                    if (SendIfMissed() || !Waited()) break;
                    if (++g_run.kind < kKindWait.size()) {
                        g_run.quietFrom = Clock::now();
                        Go(Phase::Quiet, kQuietMax);
                    } else {
                        // the last numbers still on their way
                        Go(Phase::Settle, 1500ms);
                    }
                    break;
                case Phase::Quiet: {
                    // the last step's ticks still count as that step's; this one starts once they've stopped
                    if (!SkeeverQuiet() && !Waited()) break;
                    const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - g_run.quietFrom).count();
                    if (waited >= 100) {
                        SKSE::log::info("DovahDamage: self-test waited {} ms for the {} step's ticks to stop{}", waited,
                                        st::kKinds[g_run.kind - 1], SkeeverQuiet() ? "" : " (they hadn't; going on)");
                    }
                    Go(Phase::Kind);
                    break;
                }
                case Phase::Settle:
                    if (Waited()) Go(Phase::Hits);
                    break;
                case Phase::Hits:
                    ReportHits();
                    AskProbe();
                    Go(Phase::FontsWait, 5s);
                    break;
                case Phase::FontsWait:
                    if (!TakeProbe() && !Waited()) break;
                    ReportFonts();
                    Go(Phase::Api);
                    break;
                case Phase::Api:
                    CheckApi();
                    g_run.settingsStage = 0;
                    Go(Phase::Settings);
                    break;
                case Phase::Settings: Settings(); break;
                case Phase::Cleanup: Cleanup(); break;
                case Phase::CleanupWait: CleanupWait(); break;
                case Phase::Done: Finish(); break;
                default: break;
                }
            }, [](const std::exception* error) {
                if (error) {
                    SKSE::log::error("DovahDamage: self-test stopped: {}", error->what());
                } else {
                    SKSE::log::error("DovahDamage: self-test stopped: something other than a standard exception was thrown");
                }
            });
            if (!completed) {
                st::RecoverAfterException(g_run.phase >= Phase::Cleanup, g_run.active, [] { Go(Phase::Cleanup); }, [] {
                    if (g_run.fromHub) hub::FinishSelfTest();
                });
            }
            if (g_run.active) game_thread::Next("the self-test", Tick);
        }

        void Start(bool fromHub, std::string runId, bool hubOpen)
        {
            if (g_run.active) {
                SKSE::log::warn("DovahDamage: self-test asked to start while one is running; ignored");
                if (fromHub) hub::FinishSelfTest();
                return;
            }
            g_run = Run{};
            g_run.active = true;
            g_run.fromHub = fromHub;
            g_run.hubWasOpen = hubOpen;
            g_run.runId = std::move(runId);
            g_run.started = Clock::now();
            Go(Phase::WaitWorld, 60s);
            // it runs once per ask
            const bool cleared = hub::ClearSelfTestFlag();
            SKSE::log::info("DovahDamage: self-test started {} on thread {} (game thread {}); bSelfTest {}",
                            fromHub ? std::format("by DovahHub, run {}", g_run.runId) : std::string("by bSelfTest"), game_thread::Current(),
                            game_thread::Id(), cleared ? "set back to false" : "could not be set back to false in the INI");
            game_thread::Next("the self-test", Tick);
        }

    }

    void OnGameLoaded()
    {
        if (g_run.active || !CombatCapture::GetSingleton().GetConfig().selfTest) return;
        game_thread::Run("starting the self-test", [] { Start(false, {}, false); });
    }

    void StartFromHub(const char* runJson)
    {
        const auto json = nlohmann::json::parse(runJson ? runJson : "{}", nullptr, false);
        const auto runId = json.is_object() ? json.value("runId", std::string()) : std::string();
        const bool hubOpen = json.is_object() && json.value("hubOpen", false);
        game_thread::Run("starting the self-test", [runId, hubOpen] { Start(true, runId, hubOpen); });
    }

    bool Running() noexcept
    {
        return g_run.active;
    }

    std::string OnPageReport(const char* json)
    {
        auto report = nlohmann::json::parse(json ? json : "{}", nullptr, false);
        if (!report.is_object()) report = nlohmann::json{ { "error", "not JSON" } };
        const std::scoped_lock lock(g_pageLock);
        if (!g_page) g_page = report;
        return R"({"ok":true})";
    }

    void NoteHit(const RE::Actor* target, const RE::Actor* attacker) noexcept
    {
        if (!g_watching.load(std::memory_order_relaxed) || !target) return;
        const auto kind = g_kind.load();
        if (kind < 0 || target->GetFormID() != g_target.load() || attacker != RE::PlayerCharacter::GetSingleton()) return;
        ++g_counts[static_cast<std::size_t>(kind)].hits;
        g_lastPlayerHit.store(Clock::now().time_since_epoch().count());
    }

    namespace
    {
        // a number queued for the overlay. Anything near the skeever may hit it as well (13 Nov: two other actors'
        // small ticks took the physical step's colour; 14 Nov: their shock took the heal step's), so each step
        // counts only its own source (DDA-20)
        void CountQueued(const RE::Actor* target, st::Source source, core::DamageType type) noexcept
        {
            if (!g_watching.load(std::memory_order_relaxed) || !target) return;
            const auto kind = g_kind.load();
            if (kind < 0 || target->GetFormID() != g_target.load()) return;
            if (!st::CountsFor(static_cast<std::size_t>(kind) == kHeal, source)) return;
            auto& counts = g_counts[static_cast<std::size_t>(kind)];
            ++counts.queued;
            const auto index = static_cast<std::size_t>(type);
            if (index < counts.byType.size()) ++counts.byType[index];
            int none = -1;
            counts.type.compare_exchange_strong(none, static_cast<int>(type));
        }
    }

    void NoteQueued(const RE::Actor* target, const RE::Actor* attacker, core::DamageType type) noexcept
    {
        CountQueued(target, attacker && attacker == RE::PlayerCharacter::GetSingleton() ? st::Source::PlayerDamage : st::Source::OtherDamage,
                    type);
    }

    void NoteHealing(const RE::Actor* target, core::DamageType type) noexcept
    {
        CountQueued(target, st::Source::Healing, type);
    }

    // RENDER PATH BEGIN: these three run in the overlay's update, on whatever thread it arrives on
    void NoteDrawn(std::uint32_t target, RE::GFxMovieView* movie, std::size_t index, std::string_view text) noexcept
    {
        if (!g_watching.load(std::memory_order_relaxed) || !movie) return;
        const auto kind = g_kind.load();
        if (kind < 0 || target == 0 || target != g_target.load()) return;
        // the heal step's numbers are the plus-signed ones, a damage step's the rest (DDA-20)
        if (!st::DrawnCountsFor(static_cast<std::size_t>(kind) == kHeal, text)) return;
        auto& counts = g_counts[static_cast<std::size_t>(kind)];
        ++counts.numbers;
        // the movie's own field, as the overlay made it
        char path[48]{};
        std::snprintf(path, sizeof(path), "_root.DovahDamage_%u.text", static_cast<unsigned>(index));
        RE::GFxValue value;
        if (movie->GetVariable(&value, path) && value.IsString() && std::string_view(value.GetString()).starts_with(text)) {
            ++counts.confirmed;
        }
    }

    void NoteOverlayUpdate(bool onGameThread, std::uint32_t thread) noexcept
    {
        if (!g_watching.load(std::memory_order_relaxed)) return;
        if (onGameThread) {
            ++g_onGame;
            return;
        }
        ++g_elsewhere;
        for (auto& slot : g_otherThreads) {
            auto seen = slot.load(std::memory_order_relaxed);
            if (seen == thread) return;
            if (seen == 0 && slot.compare_exchange_strong(seen, thread, std::memory_order_relaxed)) return;
            if (seen == thread) return;
        }
    }

    void OnRender(RE::GFxMovieView* movie) noexcept
    {
        if (!g_watching.load(std::memory_order_relaxed)) return;
        ++g_drawn;
        auto asked = static_cast<int>(kProbeAsked);
        if (!movie || !g_probeState.compare_exchange_strong(asked, kProbeWorking, std::memory_order_acq_rel)) return;
        try {
            for (std::size_t i = 0; i < g_probe.fonts.size(); ++i) {
                const std::array<RE::GFxValue, 2> args{ RE::GFxValue(g_probe.fonts[i].c_str()), RE::GFxValue(g_probe.texts[i].c_str()) };
                RE::GFxValue answer;
                if (movie->Invoke("dovahDamage.probeGlyphs", &answer, args.data(), static_cast<std::uint32_t>(args.size())) && answer.IsString()) {
                    g_probe.answers[i] = answer.GetString();
                }
            }
            movie->InvokeNoReturn("dovahDamage.removeProbe", nullptr, 0);
            RE::GFxValue probe;
            g_probe.gone = !movie->GetVariable(&probe, "_root.DovahDamage_Probe") || probe.IsUndefined() || probe.IsNull();
        } catch (...) {
        }
        g_probeState.store(kProbeDone, std::memory_order_release);
    }
    // RENDER PATH END
}
