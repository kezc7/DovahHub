#pragma once

// DHR-93: rays through a cell's collision, on the line-of-sight layer, for placing what DovahHeraldry sets down (a home's
// banner stand, a follower's standing banner). Game thread.
namespace dovah::Ground
{
    // true when the cell has a collision world to cast in (not yet, early in a load)
    bool CanCast(RE::TESObjectCELL* a_cell);

    // the first thing on the line from a_from to a_to that isn't someone standing there or a_skip, as a fraction of the
    // way (0..1); nullopt when the line is clear, or nothing can be cast
    std::optional<float> FirstHit(RE::TESObjectCELL* a_cell, const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, const RE::TESObjectREFR* a_skip = nullptr);

    // the height of the ground under a_at, looked for from a_up above it to a_down below it
    std::optional<float> Below(RE::TESObjectCELL* a_cell, const RE::NiPoint3& a_at, float a_up, float a_down, const RE::TESObjectREFR* a_skip = nullptr);
}
