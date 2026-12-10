#include "pch.h"
#include "Plugin.h"

#include "Timer.h"  // DHUB-217: DovahHub's one timer thread (src/Timer.h)

#include "Notice.h"
#include "GameThread.h"

#include <chrono>
#include <thread>

#include "Bounties.h"
#include "Hub.h"
#include "Saves.h"
#include "SelfTest.h"
#include "Trophies.h"
#include "Util.h"
#include "core/Bounty.h"
#include "core/Localization.h"
#include "core/Notice.h"

namespace keepsakes::notice
{
    namespace
    {
        Cooldowns         g_cooldowns;  // game thread
        std::atomic<bool> g_ready{ false };

        double Seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

        // Actor.SetLookAt(target) and, a few seconds later, ClearLookAt(): the game's own head turn, through the VM
        bool Call(RE::Actor* a_actor, std::string_view a_function, RE::TESObjectREFR* a_target)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            if (!policy || !a_actor) return false;
            const auto handle = policy->GetHandleForObject(RE::Actor::FORMTYPE, a_actor);
            if (handle == policy->EmptyHandle()) return false;
            std::unique_ptr<RE::BSScript::IFunctionArguments> arguments{ a_target ? RE::MakeFunctionArguments(std::move(a_target), false) : RE::MakeFunctionArguments() };
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
            return vm->DispatchMethodCall(handle, "Actor", std::string(a_function), arguments.get(), none);
        }

        void LookAt(RE::Actor* a_actor, RE::TESObjectREFR* a_target)
        {
            if (!Call(a_actor, "SetLookAt", a_target)) return;
            // DKS-52: dropped if another save loads meanwhile (that save's actor isn't this one's to turn)
            gamethread::After(std::chrono::seconds(5), "notice look away", [id = a_actor->GetFormID()] {
                Call(RE::TESForm::LookupByID<RE::Actor>(id), "ClearLookAt", nullptr);
            });
        }

        std::string Name(RE::Actor* a_actor) { return a_actor && a_actor->GetDisplayFullName() ? a_actor->GetDisplayFullName() : ""; }

        // someone who might remark: a living person nearby in the player's cell, not hostile, not fighting
        bool Bystander(RE::Actor* a_actor, RE::PlayerCharacter* a_player)
        {
            if (!a_actor || a_actor->IsPlayerRef() || a_actor->IsDead() || !a_actor->Is3DLoaded() || a_actor->IsInCombat()) return false;
            if (a_actor->GetParentCell() != a_player->GetParentCell() || a_actor->IsHostileToActor(a_player)) return false;
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* person = data ? data->LookupForm<RE::BGSKeyword>(0x013794, "Skyrim.esm") : nullptr;  // ActorTypeNPC
            return person && a_actor->HasKeyword(person) && !Name(a_actor).empty();
        }

        std::vector<RE::Actor*> Nearby(RE::PlayerCharacter* a_player)
        {
            std::vector<RE::Actor*> out;
            if (auto* lists = RE::ProcessLists::GetSingleton())
                for (const auto& handle : lists->highActorHandles)
                    if (auto actor = handle.get(); actor && Bystander(actor.get(), a_player)) out.push_back(actor.get());
            return out;
        }

        void Say(RE::Actor* a_actor, std::string_view a_line, std::string_view a_what)
        {
            const auto lang = util::Language();
            const auto text = Format(kSaid, lang, { Name(a_actor), std::string(a_line) });
            port::DebugNotification(text.c_str());  // DHUB-217
            logger::info("Notice: {} remarked on {}: {}", Name(a_actor), a_what, text);
        }

        // a person near a mounted trophy; a_only forces that person, whatever the cooldowns (the self-test)
        std::string Trophies(RE::Actor* a_only)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !hub::Current().trophies) return "trophies are switched off";
            const auto now = util::Now(), seconds = Seconds();
            const auto lang = util::Language();
            const auto people = a_only ? std::vector<RE::Actor*>{ a_only } : Nearby(player);
            for (const auto& shown : trophies::MountedHere()) {
                auto* piece = RE::TESForm::LookupByID<RE::TESObjectREFR>(shown.piece);
                if (!piece) continue;
                for (auto* actor : people) {
                    if (actor->GetPosition().GetDistance(piece->GetPosition()) > kTrophyReach) continue;
                    const auto key = TrophyKey(shown.id, actor->GetFormID());
                    if (!a_only && !g_cooldowns.Ready(key, now, seconds)) continue;
                    const auto line = Format(TrophyLine(static_cast<std::uint32_t>(actor->GetFormID() ^ shown.id), shown.arms), lang, { shown.name });
                    LookAt(actor, piece);
                    Say(actor, line, "the trophy " + shown.name);
                    g_cooldowns.Made(key, now, seconds);
                    return line;
                }
            }
            return a_only ? "nobody near a mounted trophy" : std::string();
        }

        void Guards()
        {
            auto*      player = RE::PlayerCharacter::GetSingleton();
            const auto hold = bounties::PlayerHold();
            const auto* row = hold.empty() ? nullptr : bounties::Table().Find(hold);
            if (!player || !hub::Current().posters || !row || row->tier == bounty::Tier::None) return;
            const auto key = PosterKey(hold);
            const auto now = util::Now(), seconds = Seconds();
            if (!g_cooldowns.Ready(key, now, seconds)) return;
            for (auto* actor : Nearby(player)) {
                bool unused = false;
                if (!actor->IsGuard() || actor->GetPosition().GetDistance(player->GetPosition()) > kGuardReach || !actor->HasLineOfSight(player, unused)) continue;
                LookAt(actor, player);
                Say(actor, std::string(Translate(kPosterLine, util::Language())), "the player's poster in " + hold);
                g_cooldowns.Made(key, now, seconds);
                return;
            }
        }

        void Tick()
        {
            if (!g_ready || selftest::Running()) return;
            auto* ui = RE::UI::GetSingleton();
            if (ui && ui->GameIsPaused()) return;
            if (Trophies(nullptr).empty()) Guards();
        }

        // DHUB-217: one beat of DovahHub's shared timer (src/Timer.h, DHUB-193), in place of a sleeping thread of its own
        void Timer()
        {
            if (g_ready) gamethread::Run("notice", Tick);
        }
    }

    void Install()
    {
        saves::OnForget([] {
            g_ready = false;
            g_cooldowns.Clear();  // another save's remarks aren't this one's
        });
        saves::OnLoaded([] { g_ready = true; });
        DovahHub::Timer::Shared().Every(std::chrono::seconds(5), Timer, DovahHub::Timer::LogName("Keepsakes: the notice"));
        logger::info("Notice: people remark on mounted trophies and your arms, and guards on your posters (one remark every {:.0f} s at most)", kGapSeconds);
    }

    std::string RemarkNowForTest(RE::FormID a_person, bool& a_said)
    {
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_person);
        auto* player = RE::PlayerCharacter::GetSingleton();
        a_said = false;
        if (!actor || !player) return "no test person";
        if (!Bystander(actor, player)) return "the test person isn't a bystander (dead, hostile, fighting, or not loaded)";
        const auto line = Trophies(actor);
        a_said = line != "nobody near a mounted trophy" && line != "trophies are switched off";
        return line;
    }
}
