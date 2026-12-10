#pragma once

#include "Model.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

// The elemental split (DDA-16), from the game's own records: a spell, enchantment, scroll or poison is fire,
// frost, shock or poison only when every one of its health-damaging effects is resisted by that element's
// resistance. Anything else stays Unknown, so a number is never given an element it may not have.
namespace dovah::core
{
    enum class Resist : std::uint8_t
    {
        None,     // not resisted (or by Magic Resistance alone)
        Fire,
        Frost,
        Shock,
        Poison,
        Other,    // disease or anything else
    };

    struct EffectInfo
    {
        bool damagesHealth{};   // a detrimental value modifier on health (value, dual, peak or absorb)
        Resist resist{ Resist::None };
        float seconds{};        // the effect's duration, 0 for a single hit
    };

    // Fire, Frost, Shock or Poison when every health-damaging effect shares that resistance; Unknown otherwise
    [[nodiscard]] DamageType ElementOf(std::span<const EffectInfo> effects) noexcept;
    // how long its damage keeps ticking: the longest health-damaging effect, 0 for none
    [[nodiscard]] float DamageSeconds(std::span<const EffectInfo> effects) noexcept;

    struct ElementInfo
    {
        DamageType type{ DamageType::Unknown };
        float seconds{};   // damage over time lasts this long after the hit
    };

    // FormID to element for every magic item and weapon in the load order. Built once on the game thread after
    // the data loads, then only read, from any thread.
    class ElementTable
    {
    public:
        // game thread, once: the entries needn't be sorted; a FormID listed twice keeps its first
        void Build(std::vector<std::pair<std::uint32_t, ElementInfo>> entries);
        // any thread: Unknown before Build, or for a form it doesn't know
        [[nodiscard]] ElementInfo Find(std::uint32_t formId) const noexcept;
        [[nodiscard]] bool Ready() const noexcept { return _ready.load(std::memory_order_acquire); }
        [[nodiscard]] std::size_t Size() const noexcept { return Ready() ? _entries.size() : 0; }

    private:
        std::vector<std::pair<std::uint32_t, ElementInfo>> _entries;
        std::atomic<bool> _ready{ false };
    };

    // After an elemental hit, a tick with no hit event from the same attacker on the same target takes its
    // element for this long after the last number it coloured (DDA-18). A burn some mod adds to a spell ticks
    // every frame or so, so it keeps its colour while it burns; a gap this long ends it.
    inline constexpr Duration kElementLinger = std::chrono::seconds(1);
    // and never longer than this after the elemental hit itself, unless the spell's own effect runs longer
    inline constexpr Duration kElementLingerCap = std::chrono::seconds(10);

    // A damage-over-time tick has no hit event of its own. It takes an element only when exactly one
    // elemental hit from the same attacker on the same target is still within its effect's duration or
    // the linger after it; with none, or two of different elements, it stays Unknown.
    class DamageOverTime
    {
    public:
        // an elemental hit at `now`; seconds is its spell's own damage duration, 0 for a single hit
        void Note(std::uint32_t target, std::uint32_t attacker, DamageType type, TimePoint now, float seconds) noexcept;
        // a tick with no hit event at `now`: the element it takes, which also keeps that element's linger going
        [[nodiscard]] DamageType Inherit(std::uint32_t target, std::uint32_t attacker, TimePoint now) noexcept;
        void Clear() noexcept { _records = {}; }

    private:
        struct Record
        {
            std::uint32_t target{};
            std::uint32_t attacker{};
            DamageType type{ DamageType::Unknown };
            TimePoint until{};   // ticks up to here take the element
            TimePoint limit{};   // and a tick never pushes until past this
        };
        std::array<Record, 32> _records{};
        std::size_t _next{};
    };

    // Whether a hit event can be this health-damage call's (handles; 0 = none). Same target, and the same
    // attacker when the event names one: another actor's hit on the same target, a moment before, must not
    // lend its element to this attacker's damage. The 14 Nov run showed the player's shock as fire beside
    // another actor's fire hit on the same foe.
    [[nodiscard]] constexpr bool EventFits(std::uint32_t eventTarget, std::uint32_t eventAggressor, std::uint32_t target,
                                           std::uint32_t attacker) noexcept
    {
        return eventTarget == target && (eventAggressor == 0 || eventAggressor == attacker);
    }

    // The colour one health-damage call takes. With a hit event of its own, its source's element decides, and
    // an elemental hit is noted for the ticks after it: a lingering colour never replaces an element the hit
    // names. Without an event, it's a tick and inherits (DDA-16, DDA-18).
    [[nodiscard]] DamageType ElementForDamage(DamageOverTime& ticks, std::uint32_t target, std::uint32_t attacker, bool hasEvent,
                                              ElementInfo element, TimePoint now) noexcept;
}
