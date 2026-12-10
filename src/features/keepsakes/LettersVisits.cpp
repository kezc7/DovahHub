#include "pch.h"
#include "Plugin.h"

#include "Letters.h"
#include "LettersShared.h"
#include "GameThread.h"
#include "Hub.h"
#include "Records.h"
#include "core/Forms.h"
#include "SelfTest.h"
#include "Util.h"
#include "core/Localization.h"
#include "core/Mail.h"
#include "core/Outbox.h"

// Letters: invitations' visits (DKS-24, DKS-25). A guest who accepted comes to the home on the day they named, when
// the player is there; they wander the home for six hours (DKS-25: one of DKS_GuestQuest's aliases, on the game's own
// sandbox package; Actor.SetDontMove when the quest isn't there), or go when the player leaves. If nobody is home within
// two days of their day, they write to say they came. Nobody is left held across a load.
namespace keepsakes::letters::detail
{
    namespace
    {
        std::string PlayerCell()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return player ? util::FormKey(player->GetParentCell()) : std::string();
        }

        // Actor.SetDontMove(bool), the game's own, through the script VM
        bool SetDontMove(RE::Actor* a_actor, bool a_dontMove)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            if (!policy || !a_actor) return false;
            const auto handle = policy->GetHandleForObject(RE::Actor::FORMTYPE, a_actor);
            if (handle == policy->EmptyHandle()) return false;
            std::unique_ptr<RE::BSScript::IFunctionArguments> arguments{ RE::MakeFunctionArguments(std::move(a_dontMove)) };
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
            return vm->DispatchMethodCall(handle, "Actor", "SetDontMove", arguments.get(), none);
        }

        // ---- DKS-25: the guests' quest (DKS_GuestQuest), whose aliases wander on DefaultSandboxCurrentLocation1024 ----

        std::map<std::uint32_t, std::int32_t> g_slots;  // a visiting letter's id -> its alias (this session)

        RE::BSTSmartPointer<RE::BSScript::Object> GuestScript()
        {
            auto* form = records::Form(forms::kGuestQuest);
            auto* quest = form ? form->As<RE::TESQuest>() : nullptr;
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            if (!quest || !policy) return nullptr;
            const auto                                handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
            RE::BSTSmartPointer<RE::BSScript::Object> object;
            if (handle == policy->EmptyHandle() || !vm->FindBoundObject(handle, "DKS_GuestQuest", object)) return nullptr;
            return object;
        }

        bool Fill(std::int32_t a_slot, RE::Actor* a_guest)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto  script = GuestScript();
            if (!vm || !script || !a_guest) return false;
            std::unique_ptr<RE::BSScript::IFunctionArguments> arguments{ RE::MakeFunctionArguments(std::move(a_slot), static_cast<RE::Actor*>(a_guest)) };
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
            return vm->DispatchMethodCall(script, "Fill", arguments.get(), none);
        }

        bool Release(std::int32_t a_slot)
        {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto  script = GuestScript();
            if (!vm || !script) return false;
            std::unique_ptr<RE::BSScript::IFunctionArguments> arguments{ RE::MakeFunctionArguments(std::move(a_slot)) };
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
            return vm->DispatchMethodCall(script, "Release", arguments.get(), none);
        }

        std::int32_t FreeSlot()
        {
            for (std::int32_t s = 0; s < static_cast<std::int32_t>(forms::kGuestSlots); ++s)
                if (std::ranges::none_of(g_slots, [&](const auto& a_used) { return a_used.second == s; })) return s;
            return -1;
        }

        void Story(const mail::Outgoing& a_letter)
        {
            const auto* hub = hub::Api();
            if (!hub || !hub::Module() || !DOVAHHUB_API::Has095(hub) || selftest::Running()) return;
            auto e = json::Value::Obj();
            e.Set("key", json::Value::Str(std::format("visit:{}", a_letter.id)));
            e.Set("kind", json::Value::Str("note"));
            e.Set("subject", json::Value::Str(a_letter.toName));
            e.Set("text", json::Value::Str(Format("{0} visited me at {1}.", util::Language(), { a_letter.toName, a_letter.homeName })));
            hub->AddStoryEvent(hub::Module(), e.Dump().c_str());
        }

        void Arrive(mail::Outgoing& a_letter, double a_now)
        {
            auto* actor = ActorOf(a_letter.to);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (const auto why = CannotWrite(a_letter.to); !actor || !player || !why.empty()) {
                a_letter.visit = mail::Outgoing::Visit::Over;
                logger::info("Letters: {} can't come to {}: {}", a_letter.toName, a_letter.homeName, why.empty() ? "not found" : why);
                return;
            }
            actor->MoveTo(player);
            // DKS-25: they wander the home on the game's sandbox package; held still only without the guests' quest
            const auto slot = FreeSlot();
            const bool wandering = slot >= 0 && Fill(slot, actor);
            if (wandering) g_slots[a_letter.id] = slot;
            const bool held = wandering || SetDontMove(actor, true);
            const auto rank = RankOf(a_letter.to);
            if (const auto after = mail::RankAfter(mail::Purpose::KeepInTouch, rank, 0)) {
                SetRank(actor, *after);
                logger::info("Letters: {}'s visit: relationship {} -> {}", a_letter.toName, rank, *after);
            }
            a_letter.visit = mail::Outgoing::Visit::Arrived;
            a_letter.arrived = a_now;
            logger::info("Letters: {} has come to visit at {} ({})", a_letter.toName, a_letter.homeName,
                wandering ? std::format("wandering the home, guest alias {}", slot) : held ? "held still: the guests' quest isn't running" : "not held: no script handle");
            util::Notify("{0} has come to visit.", { a_letter.toName });
            Story(a_letter);
        }

        void Leave(mail::Outgoing& a_letter, std::string_view a_why)
        {
            if (const auto it = g_slots.find(a_letter.id); it != g_slots.end()) {
                Release(it->second);
                g_slots.erase(it);
            }
            if (auto* actor = ActorOf(a_letter.to)) {
                SetDontMove(actor, false);
                if (a_why != "a load") util::Notify("{0} has gone home.", { a_letter.toName });
            }
            a_letter.visit = mail::Outgoing::Visit::Over;
            logger::info("Letters: {}'s visit to {} is over ({})", a_letter.toName, a_letter.homeName, a_why);
        }

        void Miss(mail::Outgoing& a_letter, double a_now)
        {
            a_letter.visit = mail::Outgoing::Visit::Missed;
            mail::Letter l;
            l.trigger = mail::Trigger::MissedVisit;
            l.voice = RankOf(a_letter.to) >= 1 ? mail::Voice::Warm : mail::Voice::Formal;
            l.from = a_letter.to;
            l.fromName = a_letter.toName;
            l.place = a_letter.homeName;
            l.extra = DateWords(a_letter.visitDay);
            l.key = std::format("missed:{}", a_letter.id);
            l.variant = Variant(l.key);
            l.queued = a_now;
            l.after = a_now;
            logger::info("Letters: {} came to {} and nobody was home; a letter follows", a_letter.toName, a_letter.homeName);
            Queue(std::move(l));
        }
    }

    void Visits(std::optional<bool> a_home)
    {
        const auto now = util::Now();
        const auto cell = PlayerCell();
        bool       changed = false;
        for (auto* o : g_outbox.Visits()) {
            switch (mail::NextVisitStep(*o, now, a_home.value_or(mail::IsHome(*o, cell)))) {
            case mail::VisitStep::Arrive: Arrive(*o, now); changed = true; break;
            case mail::VisitStep::Leave: Leave(*o, now >= o->arrived + mail::kVisitLength ? "the hours were up" : "the player left"); changed = true; break;
            case mail::VisitStep::Miss: Miss(*o, now); changed = true; break;
            case mail::VisitStep::Wait: break;
            }
        }
        // DKS-49: the letter's card says who is coming, visiting or came: drawn again when that changes
        if (changed) hub::Refresh();
    }

    void EndVisitsOnLoad()
    {
        g_slots.clear();
        for (auto* o : g_outbox.Visits())
            if (o->visit == mail::Outgoing::Visit::Arrived) Leave(*o, "a load");
        // the aliases are saved with the game: none of that save's guests stays wandering
        if (GuestScript())
            for (std::int32_t s = 0; s < static_cast<std::int32_t>(forms::kGuestSlots); ++s) Release(s);
    }
}

namespace keepsakes::letters
{
    using namespace detail;

    std::string VisitNowForTest(std::uint32_t a_outgoing)
    {
        auto* o = g_outbox.Find(a_outgoing);
        if (!o) return "no such letter";
        if (o->visit != mail::Outgoing::Visit::Accepted) return "the invitation wasn't accepted";
        logger::info("Letters: self-test shortcut: {}'s visit brought forward {:.1f} days, and the player counts as home", o->toName, o->visitDay - util::Now());
        o->visitDay = util::Now();
        Visits(true);
        return o->visit == mail::Outgoing::Visit::Arrived ? std::string() : std::string("they didn't come");
    }

    bool GuestWandersForTest(RE::FormID a_guest)
    {
        auto*       actor = RE::TESForm::LookupByID<RE::Actor>(a_guest);
        auto*       data = RE::TESDataHandler::GetSingleton();
        const auto* package = actor ? actor->GetCurrentPackage() : nullptr;
        return package && data && package->GetFormID() == data->LookupFormID(forms::kGuestPackage.local, forms::kGuestPackage.plugin);
    }

    std::string EndVisitForTest(std::uint32_t a_outgoing)
    {
        auto* o = g_outbox.Find(a_outgoing);
        if (!o || o->visit != mail::Outgoing::Visit::Arrived) return "nobody is visiting";
        Visits(false);  // as if the player had left
        return o->visit == mail::Outgoing::Visit::Over ? std::string() : std::string("they stayed");
    }
}
