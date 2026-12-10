#include "pch.h"
#include "Healing.h"

#include "CombatCapture.h"
#include "SelfTest.h"
#include "core/Healing.h"

namespace dovah::healing
{
    namespace
    {
        constexpr auto kFoeWindow = std::chrono::seconds(30);

        enum class Role
        {
            Player,
            Follower,
            Foe
        };

        core::HealingTracker g_tracker;
        bool g_watching = false;

        [[nodiscard]] bool Shown(Role role, const core::Config& config) noexcept
        {
            switch (role) {
            case Role::Player: return true;
            case Role::Follower: return config.showFollowerDamage;
            default: return config.showPlayerDamage;
            }
        }

        void Sample(RE::Actor* actor, Role role, const core::Config& config, core::TimePoint now)
        {
            if (!actor) return;
            auto* values = actor->AsActorValueOwner();
            const float health = values->GetActorValue(RE::ActorValue::kHealth);
            const float maxHealth = values->GetPermanentActorValue(RE::ActorValue::kHealth) +
                                    actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth);
            const auto window = std::chrono::duration_cast<core::Duration>(std::chrono::duration<float, std::milli>(config.smallDamageWindowMs));
            const float heal = g_tracker.Sample(actor->GetHandle().native_handle(), health, maxHealth, !actor->IsDead(), now, window,
                                                config.minimumHealing);
            if (!(heal > 0.0F) || !Shown(role, config)) return;
            core::PresentationEvent event;
            event.targetHandle = actor->GetHandle().native_handle();
            event.amount = -heal;
            event.type = core::DamageType::Healing;
            event.playerRelated = role == Role::Player;
            event.colour = config.healing;
            event.timestamp = now;
            if (CombatCapture::GetSingleton().QueueHealing(event)) selftest::NoteHealing(actor, event.type);
            if (config.debugLogging) SKSE::log::info("DovahDamage: healing {:.1f} on {:08X}", heal, actor->GetFormID());
        }
    }

    void Update(const core::Config& config, core::TimePoint now) noexcept
    {
        try {
            if (!config.enabled || !config.showHealing) {
                // when it's back on, each actor starts again rather than showing everything since
                if (g_watching) g_tracker.Clear();
                g_watching = false;
                return;
            }
            g_watching = true;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return;
            Sample(player, Role::Player, config, now);
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                for (const auto& handle : lists->highActorHandles) {
                    auto actor = handle.get();
                    if (actor && actor.get() != player && actor->IsPlayerTeammate()) Sample(actor.get(), Role::Follower, config, now);
                }
            }
            std::array<RE::RefHandle, 16> foes{};
            const auto count = CombatCapture::GetSingleton().RecentTargets(foes.data(), foes.size(), now, kFoeWindow);
            for (std::size_t i = 0; i < count; ++i) {
                auto actor = RE::Actor::LookupByHandle(foes[i]);
                if (actor && actor.get() != player && !actor->IsPlayerTeammate()) Sample(actor.get(), Role::Foe, config, now);
            }
        } catch (...) {
        }
    }

    void Clear() noexcept
    {
        g_tracker.Clear();
    }
}
