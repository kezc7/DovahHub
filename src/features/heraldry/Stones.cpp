#include "pch.h"
#include "Plugin.h"

#include "HeraldParts.h"

#include "GameThread.h"
#include "core/heraldry/Blazon.h"

namespace dovah::Herald::detail
{
    // ---- DHR-38: provisional first arms wait for the first standing stone --------------------------------------------

    // Game thread. Cheap when the arms aren't provisional.
    void CheckStone()
    {
        GameThread::Note("the standing stone check");
        if (Store().Provisional("player")) ReseedForStone(Context());
    }

    // The stone's ability arrives a moment after the stone is activated, and its effects apply to the player: look
    // then, once per burst.
    void CheckStoneSoon()
    {
        static std::atomic_bool pending = false;
        if (!Store().Provisional("player") || pending.exchange(true)) return;
        // DHR-94: at 0.5, 2.5 and 8.5 s, on the pump; the last lets the next burst ask again
        // DHR-95: the last lets go even when another save was loaded since (it then checks nothing), so the stone is
        // still looked at in the new one
        for (const int ms : { 500, 2500, 8500 })
            GameThread::After("the standing stone check", std::chrono::milliseconds(ms), [last = ms == 8500, save = GameThread::Save()] {
                if (save == GameThread::Save()) CheckStone();
                if (last) pending = false;
            }, GameThread::Saves::Any);
    }

    struct StoneSink final : RE::BSTEventSink<RE::TESActivateEvent>, RE::BSTEventSink<RE::TESMagicEffectApplyEvent>
    {
        RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_event, RE::BSTEventSource<RE::TESActivateEvent>*) override
        {
            if (a_event && a_event->actionRef.get() == RE::PlayerCharacter::GetSingleton()) CheckStoneSoon();
            return RE::BSEventNotifyControl::kContinue;
        }

        RE::BSEventNotifyControl ProcessEvent(const RE::TESMagicEffectApplyEvent* a_event, RE::BSTEventSource<RE::TESMagicEffectApplyEvent>*) override
        {
            if (a_event && a_event->target.get() == RE::PlayerCharacter::GetSingleton()) CheckStoneSoon();
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    // A save from before 0.4.1 has no PROV record. Its player arms are still the untouched no-stone seed when they
    // equal what seeding with no stone gives this character now: then they are provisional too.
    void MarkOlderSave()
    {
        if (g_provisionalRead || Store().Provisional("player")) return;
        const auto arms = Store().Get("player");
        if (!arms) return;
        auto who = PlayerCharacter();
        who.stone.clear();
        if (!(*arms == Seeded(who))) return;
        Store().SetProvisional("player", true);
        logger::info("arms: this save's arms are the first ones seeded before a standing stone, untouched: provisional");
    }

    bool g_provisionalRead = false;

    void InstallStones()
    {
        static StoneSink sink;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESActivateEvent>(&sink);
            events->AddEventSink<RE::TESMagicEffectApplyEvent>(&sink);
        }
    }
}
