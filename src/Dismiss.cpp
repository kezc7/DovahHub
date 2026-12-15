#include "pch.h"
#include "Dismiss.h"
#include "UiText.h"

#include "api/DFC_API.h"

#include <memory>
#include <string>

#undef GetObject  // windows.h's, over BSScript::Variable::GetObject

namespace DovahHub::Dismiss
{
    namespace
    {
        using ScriptObjectPtr = RE::BSTSmartPointer<RE::BSScript::Object>;

        // NFF's controller quest, as NFF's own DialogueFollowerScript finds it (GetFormFromFile).
        constexpr RE::FormID kNffController = 0x434F;
        constexpr std::string_view kNffPlugin = "nwsFollowerFramework.esp";
        // Skyrim.esm.
        constexpr RE::FormID kDialogueFollower = 0x750BA;
        constexpr RE::FormID kCurrentFollowerFaction = 0x5C84E;

        ScriptObjectPtr QuestScript(RE::TESQuest* a_quest, const char* a_script)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            if (!a_quest || !policy) {
                return nullptr;
            }
            const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, a_quest);
            ScriptObjectPtr object;
            if (handle == policy->EmptyHandle() || !vm->FindBoundObject(handle, a_script, object)) {
                return nullptr;
            }
            return object;
        }

        // The script engine's own object for an actor, made the way it is when a script is handed one.
        ScriptObjectPtr ActorScript(RE::Actor* a_actor)
        {
            RE::BSScript::Variable variable;
            variable.Pack(a_actor);
            return variable.IsObject() ? variable.GetObject() : nullptr;
        }

        template <class... Args>
        bool Call(ScriptObjectPtr a_object, const char* a_function, Args... a_args)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm || !a_object) {
                return false;
            }
            std::unique_ptr<RE::BSScript::IFunctionArguments> arguments{ RE::MakeFunctionArguments(std::move(a_args)...) };
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
            const bool started = vm->DispatchMethodCall(a_object, a_function, arguments.get(), none);
            if (!started) {
                logger::warn("DovahHub: dismiss: {} could not be started", a_function);
            }
            return started;
        }

        // Whether one of the quest's aliases holds the actor.
        bool HeldBy(RE::TESQuest* a_quest, RE::Actor* a_actor)
        {
            if (!a_quest) {
                return false;
            }
            for (const auto* alias : a_quest->aliases) {
                if (alias && a_quest->GetAliasedRef(alias->aliasID).get().get() == a_actor) {
                    return true;
                }
            }
            return false;
        }

        // The follower system's own dismiss: NFF's when it is installed (it replaces the game's
        // DialogueFollowerScript with one that only dismisses the speaker), else the game's.
        std::string Normal(RE::Actor* a_actor)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!data) {
                return "none";
            }
            if (auto* nff = data->LookupForm<RE::TESQuest>(kNffController, kNffPlugin)) {
                // NFF keeps its followers in this quest's aliases and does nothing for anyone else
                // (custom-AI followers it is told to leave alone). 0, 0: its usual dismissed notice,
                // no spoken line, at once.
                if (!HeldBy(nff, a_actor)) {
                    logger::info("DovahHub: dismiss {:08X}: none, NFF's controller quest {:08X} has {} alias(es) and none holds them",
                                 a_actor->GetFormID(), nff->GetFormID(), nff->aliases.size());
                    return "none";
                }
                const auto script = QuestScript(nff, "nwsFollowerControllerScript");
                if (script && Call(script, "RemoveFollower", a_actor, static_cast<std::int32_t>(0), static_cast<std::int32_t>(0))) {
                    return "nff";
                }
                logger::warn("DovahHub: dismiss {:08X}: none, NFF's controller quest {:08X} ({} alias(es)) holds them but {} wasn't found or didn't start",
                             a_actor->GetFormID(), nff->GetFormID(), nff->aliases.size(), script ? "RemoveFollower" : "nwsFollowerControllerScript");
                return "none";
            }
            auto* quest = data->LookupForm<RE::TESQuest>(kDialogueFollower, "Skyrim.esm");
            if (HeldBy(quest, a_actor)) {
                const auto script = QuestScript(quest, "DialogueFollowerScript");
                if (script && Call(script, "DismissFollower", static_cast<std::int32_t>(0), static_cast<std::int32_t>(0))) {
                    return "game";
                }
                logger::warn("DovahHub: dismiss {:08X}: none, DialogueFollower holds them but {} wasn't found or didn't start",
                             a_actor->GetFormID(), script ? "DismissFollower" : "DialogueFollowerScript");
                return "none";
            }
            logger::info("DovahHub: dismiss {:08X}: none, no NFF, and DialogueFollower {} ({} alias(es)) doesn't hold them",
                         a_actor->GetFormID(), quest ? "is there" : "is missing", quest ? quest->aliases.size() : 0);
            return "none";
        }
    }

    nlohmann::json Companion(RE::Actor* a_actor, bool a_force)
    {
        nlohmann::json result{ { "ok", false }, { "route", "none" }, { "message", "" } };
        if (!a_actor) {
            result["message"] = "They aren't here.";
            return result;
        }
        const char* rawName = a_actor->GetDisplayFullName();
        const std::string name = rawName && *rawName ? rawName : "They";
        // DFC's slot alias holds its members: clearing their flags here would leave DFC and the game
        // out of step, so neither kind is force kicked.
        if (const auto* dfc = DFC_API::RequestApi2(); dfc && dfc->GetFollowerKind && dfc->Dismiss) {
            const auto kind = dfc->GetFollowerKind(a_actor->GetFormID());
            if (kind == DFC_API::kFollowerOwnAI) {
                result["route"] = "own";
                result["message"] = Ui("{0} follows you their own way; part ways in their dialogue.", name);
                logger::info("DovahHub: dismiss {:08X} {}: own (DFC leaves them to their own AI){}", a_actor->GetFormID(), name, a_force ? ", force kick refused" : "");
                return result;
            }
            if (kind == DFC_API::kFollowerMember) {
                const auto done = dfc->Dismiss(a_actor->GetFormID());
                if (done != DFC_API::Result::NotInParty) {
                    result["route"] = "dfc";
                    result["ok"] = done == DFC_API::Result::Ok;
                    result["message"] = done == DFC_API::Result::Ok ? Ui("{0} left your party.", name) :
                                        done == DFC_API::Result::NotReady ? Ui("Dovah Follower Control is switched off, so {0} can't be dismissed here.", name) :
                                                                            Ui("Dovah Follower Control didn't dismiss {0}.", name);
                    logger::info("DovahHub: dismiss {:08X} {}: dfc -> {}{}", a_actor->GetFormID(), name, static_cast<int>(done), a_force ? ", force kick refused" : "");
                    return result;
                }
                logger::info("DovahHub: dismiss {:08X}: DFC called them a member but its Dismiss says not in the party; trying the other routes", a_actor->GetFormID());
            }
        } else if (const auto* dfc1 = DFC_API::RequestApi(); dfc1 && dfc1->IsInParty && dfc1->Command && dfc1->IsInParty(a_actor->GetFormID())) {
            // DHUB-282: Follower Control before 0.9.2 (API version 1) has no Dismiss or follower kinds, only its dismiss
            // command for a member, which it runs at the next frame (Ok means it took it). Its members are still
            // dismissed through it, never force kicked, so DFC and the game stay in step.
            const auto done = dfc1->Command(a_actor->GetFormID(), DFC_API::kCommandDismiss);
            if (done != DFC_API::Result::NotInParty) {
                result["route"] = "dfc";
                result["ok"] = done == DFC_API::Result::Ok;
                result["message"] = done == DFC_API::Result::Ok ? Ui("{0} is dismissed.", name) :
                                    done == DFC_API::Result::NotReady ? Ui("Dovah Follower Control is switched off, so {0} can't be dismissed here.", name) :
                                                                        Ui("Dovah Follower Control didn't dismiss {0}.", name);
                logger::info("DovahHub: dismiss {:08X} {}: dfc (API 1) -> {}{}", a_actor->GetFormID(), name, static_cast<int>(done), a_force ? ", force kick refused" : "");
                return result;
            }
            logger::info("DovahHub: dismiss {:08X}: DFC (API 1) called them a member but its dismiss says not in the party; trying the other routes", a_actor->GetFormID());
        }
        const auto route = Normal(a_actor);
        if (!a_force) {
            result["route"] = route;
            result["ok"] = route != "none";
            result["message"] = route == "nff" ? Ui("NFF is dismissing {0}.", name) :
                                route == "game" ? Ui("{0} is dismissed.", name) :
                                                  Ui("Neither NFF nor the game's follower system has {0}: they likely keep their own AI. Force kick can still clear the game's follower marks.", name);
            logger::info("DovahHub: dismiss {:08X} {}: {}", a_actor->GetFormID(), name, route);
            return result;
        }
        // The teammate flag, the current-follower faction and waiting, as the follower systems clear them.
        const auto actor = ActorScript(a_actor);
        bool started = Call(actor, "SetPlayerTeammate", false, true);
        auto* faction = RE::TESForm::LookupByID<RE::TESFaction>(kCurrentFollowerFaction);
        if (faction && a_actor->IsInFaction(faction)) {
            started = Call(actor, "SetFactionRank", faction, static_cast<std::int32_t>(-1)) && started;
        }
        started = Call(actor, "SetActorValue", RE::BSFixedString("WaitingForPlayer"), 0.0f) && started;
        started = Call(actor, "EvaluatePackage") && started;
        result["route"] = "force";
        result["ok"] = started;
        result["message"] = started ? Ui("{0} is no longer marked as following you.", name) : "The game's script engine didn't take the kick.";
        logger::info("DovahHub: force kick {:08X} {}: {} ({})", a_actor->GetFormID(), name, started ? "sent" : "failed", route);
        return result;
    }
}
