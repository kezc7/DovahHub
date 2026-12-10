#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

// Numbers you can read in a big fight (DDA-16): the rules for which number gives way, which hits merge, how
// a target's numbers stack and how far-off numbers shrink. Templates over the slot type so the overlay's
// own slots are used as they are; the unit tests use a plain struct.
namespace dovah::core::crowd
{
    // a target's numbers stack upwards, newest at the bottom, this many movie pixels apart at scale 1
    inline constexpr float kStackStep = 20.0F;
    // and the older ones fade a little more, to this at the least
    inline constexpr float kStackFadeFloor = 0.55F;

    // older numbers in a target's stack are drawn a little fainter: 1, 0.85, 0.7, ... down to the floor
    [[nodiscard]] constexpr float StackAlpha(std::size_t stackIndex) noexcept
    {
        return (std::max)(kStackFadeFloor, 1.0F - 0.15F * static_cast<float>(stackIndex));
    }

    // far-off numbers shrink, to 65% at the render distance
    [[nodiscard]] constexpr float DistanceScale(float distance, float renderDistance) noexcept
    {
        if (!(renderDistance > 0.0F) || !(distance > 0.0F)) return 1.0F;
        return std::clamp(1.0F - 0.35F * (distance / renderDistance), 0.65F, 1.0F);
    }

    // When a target already shows `cap` numbers, the newest of them that is the same kind (type and whether
    // it's the player's) takes the new hit; -1 when there's room or none matches. live/target/kind/born read a slot.
    template <class Slots, class Live, class TargetOf, class KindOf, class Born>
    [[nodiscard]] std::ptrdiff_t MergeInto(const Slots& slots, std::uint32_t target, std::uint32_t kind, std::size_t cap, Live live,
                                           TargetOf targetOf, KindOf kindOf, Born born)
    {
        std::size_t count = 0;
        std::ptrdiff_t newest = -1;
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (!live(slots[i]) || targetOf(slots[i]) != target) continue;
            ++count;
            if (kindOf(slots[i]) != kind) continue;
            if (newest < 0 || born(slots[static_cast<std::size_t>(newest)]) < born(slots[i])) newest = static_cast<std::ptrdiff_t>(i);
        }
        return count >= cap ? newest : -1;
    }

    // The screen is full (`cap` live numbers): a player-related newcomer pushes off the oldest number that isn't
    // the player's; anything else, or a screen full of the player's own, gets -1 and isn't shown.
    template <class Slots, class Live, class Mine, class Born>
    [[nodiscard]] std::ptrdiff_t GiveWayTo(const Slots& slots, bool newcomerIsMine, std::size_t cap, Live live, Mine mine, Born born)
    {
        std::size_t count = 0;
        for (const auto& slot : slots) count += live(slot) ? 1 : 0;
        if (count < cap) return -2;  // room
        if (!newcomerIsMine) return -1;
        std::ptrdiff_t oldest = -1;
        for (std::size_t i = 0; i < slots.size(); ++i) {
            if (!live(slots[i]) || mine(slots[i])) continue;
            if (oldest < 0 || born(slots[i]) < born(slots[static_cast<std::size_t>(oldest)])) oldest = static_cast<std::ptrdiff_t>(i);
        }
        return oldest;
    }
    // DDA-41: a standout hit (a critical, a sneak attack, a head hit, or damage from fMassiveDamageThreshold) is drawn
    // `emphasis` times bigger. Two reasons or more add half as much again, so a sneak critical to the head stands out
    // from a plain critical, and kEmphasisCap stops it there. Healing is never emphasised. emphasis 1 (the default) is off.
    inline constexpr float kEmphasisCap = 2.5F;

    [[nodiscard]] constexpr float EmphasisFactor(bool critical, bool sneak, bool head, bool massive, float emphasis) noexcept
    {
        if (!(emphasis > 1.0F)) return 1.0F;
        const int reasons = (critical ? 1 : 0) + (sneak ? 1 : 0) + (head ? 1 : 0) + (massive ? 1 : 0);
        if (reasons == 0) return 1.0F;
        const float extra = (emphasis - 1.0F) * (reasons > 1 ? 1.5F : 1.0F);
        return (std::min)(1.0F + extra, kEmphasisCap);
    }

    [[nodiscard]] constexpr float NumberHeight(float scale, bool hasLabel) noexcept
    {
        return (hasLabel ? 42.0F : 26.0F) * scale;
    }

    struct StackNumber
    {
        bool visible{};
        bool emphasized{};
        std::uint32_t target{};
        std::int64_t born{};
        std::uint32_t serial{};
        float y{};
        float height{};
    };

    // Keep the newest number in place. In a stack with an emphasized number, older numbers make enough
    // room for both heights and keep their order even when several hits arrived in the same frame.
    template <std::size_t N>
    void FitEmphasizedStacks(std::array<StackNumber, N>& numbers) noexcept
    {
        if (std::none_of(numbers.begin(), numbers.end(), [](const auto& n) { return n.visible && n.emphasized; })) return;
        constexpr float gap = 2.0F;
        std::array<std::size_t, N> order{};
        std::size_t count = 0;
        for (std::size_t i = 0; i < N; ++i) {
            if (!numbers[i].visible) continue;
            const auto target = numbers[i].target;
            if (std::any_of(numbers.begin(), numbers.end(), [target](const auto& n) { return n.visible && n.emphasized && n.target == target; })) {
                order[count++] = i;
            }
        }
        std::sort(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(count), [&](std::size_t a, std::size_t b) {
            const auto& lhs = numbers[a];
            const auto& rhs = numbers[b];
            if (lhs.target != rhs.target) return lhs.target < rhs.target;
            if (lhs.born != rhs.born) return lhs.born > rhs.born;
            return lhs.serial > rhs.serial;
        });
        for (std::size_t i = 1; i < count; ++i) {
            auto& older = numbers[order[i]];
            const auto& newer = numbers[order[i - 1]];
            if (older.target == newer.target) {
                older.y = (std::min)(older.y, newer.y - (older.height + newer.height) * 0.5F - gap);
            }
        }
    }

    // DDA-42: a label's width in characters of Latin text: a character of three or more UTF-8 bytes (Chinese, Japanese,
    // Korean) is about two of them
    [[nodiscard]] constexpr std::size_t TextUnits(std::string_view text) noexcept
    {
        std::size_t units = 0;
        for (std::size_t i = 0; i < text.size(); ++i) {
            const auto byte = static_cast<unsigned char>(text[i]);
            if ((byte & 0xC0U) == 0x80U) continue;
            units += byte >= 0xE0U ? 2 : 1;
        }
        return units;
    }

    // DDA-42: a number's box on screen, in movie pixels: its centre (y grows downwards) and its size
    struct Box
    {
        bool live{};
        std::uint32_t group{};  // the target: one target's own numbers stack already and are never moved apart
        float x{};
        float y{};
        float w{};
        float h{};
    };

    // DDA-42: how far up (movie pixels, never down) each box moves so it doesn't overlap a box of another target that
    // was placed before it. order lists the live boxes oldest first, so a new number makes way and an old one stays put.
    // A box moves at most maxLift, and the work is bounded: at most kSeparatePasses moves for each of the 64 boxes
    // against every earlier one.
    inline constexpr int kSeparatePasses = 8;

    template <std::size_t N>
    void SeparateGroups(const std::array<Box, N>& boxes, const std::array<std::uint8_t, N>& order, std::size_t count, float gap,
                        float maxLift, std::array<float, N>& lift) noexcept
    {
        lift.fill(0.0F);
        count = (std::min)(count, N);
        for (std::size_t k = 0; k < count; ++k) {
            const std::size_t i = order[k];
            if (i >= N || !boxes[i].live) continue;
            const auto& me = boxes[i];
            for (int pass = 0; pass < kSeparatePasses; ++pass) {
                bool moved = false;
                for (std::size_t m = 0; m < k; ++m) {
                    const std::size_t j = order[m];
                    if (j >= N || !boxes[j].live || boxes[j].group == me.group) continue;
                    const auto& other = boxes[j];
                    const float myY = me.y - lift[i];
                    const float otherY = other.y - lift[j];
                    const bool across = (me.x > other.x ? me.x - other.x : other.x - me.x) < (me.w + other.w) * 0.5F;
                    const bool down = (myY > otherY ? myY - otherY : otherY - myY) < (me.h + other.h) * 0.5F;
                    if (!across || !down) continue;
                    // just above the other box, with a gap
                    const float wanted = me.y - (otherY - other.h * 0.5F - gap - me.h * 0.5F);
                    if (wanted > lift[i]) {
                        lift[i] = (std::min)(wanted, maxLift);
                        moved = true;
                    }
                }
                if (!moved || lift[i] >= maxLift) break;
            }
        }
    }

    // DDA-42: numbers move apart by target, not one by one. Each target gets one box, the union of its numbers' boxes,
    // so a target's own stack moves up as one block and keeps its order; moving numbers singly pushed a new number into
    // its own target's older ones. rank orders the numbers by age (smaller is older); a target ranks by its oldest
    // number, and the newer target makes way. lift is per number: its target's.
    template <std::size_t N>
    void SeparateTargets(const std::array<Box, N>& numbers, const std::array<std::int64_t, N>& rank, float gap, float maxLift,
                         std::array<float, N>& lift) noexcept
    {
        std::array<Box, N> targets{};
        std::array<float, N> left{}, right{}, top{}, bottom{};
        std::array<std::int64_t, N> oldest{};
        std::array<std::size_t, N> of{};
        std::size_t count = 0;
        for (std::size_t i = 0; i < N; ++i) {
            const auto& box = numbers[i];
            if (!box.live) continue;
            std::size_t g = 0;
            while (g < count && targets[g].group != box.group) ++g;
            const float l = box.x - box.w * 0.5F, r = box.x + box.w * 0.5F, t = box.y - box.h * 0.5F, b = box.y + box.h * 0.5F;
            if (g == count) {
                ++count;
                targets[g] = { true, box.group };
                left[g] = l, right[g] = r, top[g] = t, bottom[g] = b;
                oldest[g] = rank[i];
            } else {
                left[g] = (std::min)(left[g], l), right[g] = (std::max)(right[g], r);
                top[g] = (std::min)(top[g], t), bottom[g] = (std::max)(bottom[g], b);
                oldest[g] = (std::min)(oldest[g], rank[i]);
            }
            of[i] = g;
        }
        std::array<std::uint8_t, N> order{};
        for (std::size_t g = 0; g < count; ++g) {
            targets[g].x = (left[g] + right[g]) * 0.5F;
            targets[g].y = (top[g] + bottom[g]) * 0.5F;
            targets[g].w = right[g] - left[g];
            targets[g].h = bottom[g] - top[g];
            order[g] = static_cast<std::uint8_t>(g);
        }
        std::sort(order.begin(), order.begin() + static_cast<std::ptrdiff_t>(count), [&](std::uint8_t a, std::uint8_t b) { return oldest[a] < oldest[b]; });
        std::array<float, N> targetLift{};
        SeparateGroups(targets, order, count, gap, maxLift, targetLift);
        for (std::size_t i = 0; i < N; ++i) lift[i] = numbers[i].live ? targetLift[of[i]] : 0.0F;
    }

    // DDA-42: a number's lift moves towards where it should be by at most step a frame, so numbers glide apart
    // rather than jump
    [[nodiscard]] constexpr float EaseToward(float current, float target, float step) noexcept
    {
        if (target > current) return (std::min)(target, current + step);
        return (std::max)(target, current - step);
    }
}
