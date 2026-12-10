#include "core/Elements.h"

#include <algorithm>
#include <optional>

namespace dovah::core
{
    DamageType ElementOf(std::span<const EffectInfo> effects) noexcept
    {
        std::optional<Resist> shared;
        for (const auto& effect : effects) {
            if (!effect.damagesHealth) continue;
            if (shared && *shared != effect.resist) return DamageType::Unknown;
            shared = effect.resist;
        }
        if (!shared) return DamageType::Unknown;
        switch (*shared) {
        case Resist::Fire: return DamageType::Fire;
        case Resist::Frost: return DamageType::Frost;
        case Resist::Shock: return DamageType::Shock;
        case Resist::Poison: return DamageType::Poison;
        default: return DamageType::Unknown;
        }
    }

    float DamageSeconds(std::span<const EffectInfo> effects) noexcept
    {
        float seconds = 0.0F;
        for (const auto& effect : effects) {
            if (effect.damagesHealth) seconds = (std::max)(seconds, effect.seconds);
        }
        return seconds;
    }

    void ElementTable::Build(std::vector<std::pair<std::uint32_t, ElementInfo>> entries)
    {
        if (Ready()) return;
        std::stable_sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        entries.erase(std::unique(entries.begin(), entries.end(), [](const auto& a, const auto& b) { return a.first == b.first; }),
                      entries.end());
        _entries = std::move(entries);
        _ready.store(true, std::memory_order_release);
    }

    ElementInfo ElementTable::Find(std::uint32_t formId) const noexcept
    {
        if (!Ready() || formId == 0) return {};
        const auto it = std::lower_bound(_entries.begin(), _entries.end(), formId, [](const auto& entry, std::uint32_t id) { return entry.first < id; });
        return it != _entries.end() && it->first == formId ? it->second : ElementInfo{};
    }

    void DamageOverTime::Note(std::uint32_t target, std::uint32_t attacker, DamageType type, TimePoint now, float seconds) noexcept
    {
        if (target == 0 || type == DamageType::Unknown) return;
        // the spell's own ticks run for its duration (and half a second for the last one to land)
        const TimePoint own = seconds > 0.0F
            ? now + std::chrono::duration_cast<Duration>(std::chrono::duration<float>(seconds + 0.5F))
            : now;
        const TimePoint until = (std::max)(own, now + kElementLinger);
        const TimePoint limit = (std::max)(own, now + kElementLingerCap);
        // the same element again from the same attacker on the same target just runs longer
        for (auto& record : _records) {
            if (record.target == target && record.attacker == attacker && record.type == type) {
                record.until = (std::max)(record.until, until);
                record.limit = (std::max)(record.limit, limit);
                return;
            }
        }
        _records[_next++ % _records.size()] = { target, attacker, type, until, limit };
    }

    DamageType DamageOverTime::Inherit(std::uint32_t target, std::uint32_t attacker, TimePoint now) noexcept
    {
        std::optional<DamageType> found;
        for (const auto& record : _records) {
            if (record.target != target || record.attacker != attacker || now > record.until) continue;
            if (found && *found != record.type) return DamageType::Unknown;
            found = record.type;
        }
        if (!found) return DamageType::Unknown;
        // a burn that keeps ticking keeps its colour, up to the cap
        for (auto& record : _records) {
            if (record.target == target && record.attacker == attacker && record.type == *found) {
                record.until = (std::min)(record.limit, (std::max)(record.until, now + kElementLinger));
            }
        }
        return *found;
    }

    DamageType ElementForDamage(DamageOverTime& ticks, std::uint32_t target, std::uint32_t attacker, bool hasEvent, ElementInfo element,
                                TimePoint now) noexcept
    {
        if (!hasEvent) return ticks.Inherit(target, attacker, now);
        const bool elemental = element.type == DamageType::Fire || element.type == DamageType::Frost || element.type == DamageType::Shock ||
                               element.type == DamageType::Poison;
        if (elemental) ticks.Note(target, attacker, element.type, now, element.seconds);
        return element.type;
    }
}
