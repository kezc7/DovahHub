#include "pch.h"
#include "Elements.h"

#include "GameThread.h"

namespace dovah::elements
{
    namespace
    {
        core::ElementTable g_table;

        [[nodiscard]] core::Resist ResistOf(RE::ActorValue value) noexcept
        {
            switch (value) {
            case RE::ActorValue::kNone: return core::Resist::None;
            case RE::ActorValue::kResistFire: return core::Resist::Fire;
            case RE::ActorValue::kResistFrost: return core::Resist::Frost;
            case RE::ActorValue::kResistShock: return core::Resist::Shock;
            case RE::ActorValue::kPoisonResist: return core::Resist::Poison;
            default: return core::Resist::Other;
            }
        }

        [[nodiscard]] core::ElementInfo ElementOf(const RE::MagicItem* item)
        {
            if (!item) return {};
            std::vector<core::EffectInfo> effects;
            for (const auto* effect : item->effects) {
                const auto* base = effect ? effect->baseEffect : nullptr;
                if (!base) continue;
                const auto archetype = base->GetArchetype();
                const bool modifier = archetype == RE::EffectArchetypes::ArchetypeID::kValueModifier ||
                                      archetype == RE::EffectArchetypes::ArchetypeID::kDualValueModifier ||
                                      archetype == RE::EffectArchetypes::ArchetypeID::kPeakValueModifier ||
                                      archetype == RE::EffectArchetypes::ArchetypeID::kAbsorb;
                const bool health = base->data.primaryAV == RE::ActorValue::kHealth ||
                                    (archetype == RE::EffectArchetypes::ArchetypeID::kDualValueModifier &&
                                     base->data.secondaryAV == RE::ActorValue::kHealth);
                effects.push_back({ modifier && health && base->IsDetrimental(), ResistOf(base->data.resistVariable),
                                    static_cast<float>(effect->effectItem.duration) });
            }
            return { core::ElementOf(effects), core::DamageSeconds(effects) };
        }

        template <class T>
        void AddItems(RE::TESDataHandler& data, std::vector<std::pair<std::uint32_t, core::ElementInfo>>& entries, std::size_t& known)
        {
            for (auto* item : data.GetFormArray<T>()) {
                if (!item) continue;
                const auto info = ElementOf(item);
                if (info.type == core::DamageType::Unknown) continue;
                entries.emplace_back(item->GetFormID(), info);
                ++known;
            }
        }
    }

    void Build()
    {
        if (!game_thread::OnIt()) game_thread::WarnOff("building the element table");
        auto* data = RE::TESDataHandler::GetSingleton();
        if (!data) {
            SKSE::log::warn("DovahDamage: no data handler, so every hit's element stays unknown");
            return;
        }
        std::vector<std::pair<std::uint32_t, core::ElementInfo>> entries;
        std::size_t magic = 0;
        AddItems<RE::SpellItem>(*data, entries, magic);
        AddItems<RE::EnchantmentItem>(*data, entries, magic);
        AddItems<RE::ScrollItem>(*data, entries, magic);
        AddItems<RE::AlchemyItem>(*data, entries, magic);
        std::size_t weapons = 0;
        for (auto* weapon : data->GetFormArray<RE::TESObjectWEAP>()) {
            if (!weapon) continue;
            // a staff's hit is its spell's; any other weapon's own hit is physical
            const auto info = weapon->IsStaff() ? ElementOf(weapon->formEnchanting) : core::ElementInfo{ core::DamageType::Physical, 0.0F };
            if (info.type == core::DamageType::Unknown) continue;
            entries.emplace_back(weapon->GetFormID(), info);
            ++weapons;
        }
        g_table.Build(std::move(entries));
        SKSE::log::info("DovahDamage: elements known for {} spells, enchantments, scrolls and poisons and {} weapons", magic, weapons);
    }

    const core::ElementTable& Table() noexcept
    {
        return g_table;
    }
}
