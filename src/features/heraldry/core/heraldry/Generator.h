#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/heraldry/Arms.h"

namespace dovah::heraldry
{
    // FNV-1a to a 32-bit seed, then mulberry32: the same numbers as the page's reference generator (arms.js).
    std::uint32_t Hash(std::string_view a_text);

    class Random
    {
    public:
        explicit Random(std::uint32_t a_seed) : _state(a_seed) {}
        explicit Random(std::string_view a_seed) : _state(Hash(a_seed)) {}

        double Next();  // [0, 1)
        template <class T>
        const T& Pick(std::span<const T> a_list) { return a_list[static_cast<std::size_t>(Next() * a_list.size())]; }
        // index into a_weights, chosen by weight (zero weights never chosen)
        std::size_t Weighted(std::span<const double> a_weights);

    private:
        std::uint32_t _state;
    };

    // The parts a roll may keep. A locked part stays as it is in the base arms; the rest are drawn again.
    struct Locks
    {
        bool shape = false;
        bool field = false;        // the division
        bool tinctures = false;    // the field's tinctures
        bool ordinaries = false;   // every ordinary, with its tincture
        bool fieldCharges = false; // the field group, with its tincture
        bool chiefCharges = false; // the group on the chief
    };

    // Leanings for a roll: a palette (from race) and a charge family (from the standing stone).
    struct Leanings
    {
        enum class First : std::uint8_t { Either, Metal, Colour };
        First                 first = First::Either;  // the field's first tincture class
        std::vector<Tincture> metals;
        std::vector<Tincture> colours;
        std::vector<Charge>   charges;                // empty: any charge
        bool                  alwaysCharge = false;   // a field group every time (seeded first arms)
        std::vector<Charge>   barred;                 // DHR-20: charges not earned yet, never chosen (empty: none)
    };

    // Draws the unlocked parts until the arms follow the rule of tincture (up to 400 tries), keeping what is locked.
    // If the locked parts break the rule themselves, the last try comes back and Problems() says why.
    Arms Roll(Random& a_random, const Arms& a_base, const Locks& a_locks, const Leanings& a_leanings = {});

    // ---- seeded first arms (docs/DESIGN.md §6) ------------------------------------------------------------------------
    struct Character
    {
        std::string name;
        std::string race;   // short name ("nord") or FormKey ("Skyrim.esm|0x13746")
        std::string stone;  // short name ("warrior") or FormKey; empty before Helgen
        std::string seed;   // the save's own id, so reloading never changes the arms
    };

    // The race's palette and the stone's charge family; an unknown race leans nowhere, no stone means a family from
    // the race.
    Leanings LeaningsFor(const Character& a_who);

    // The standing stone a spell belongs to ("warrior", ...), by the spell's FormKey ("Skyrim.esm|0xE5F4C"); empty for
    // any other spell. The thirteen doom...Ability spells the stones give, read from Skyrim.esm (DHR-7).
    std::string_view StoneOfSpell(std::string_view a_formKey);
    Arms     Seeded(const Character& a_who);
}
