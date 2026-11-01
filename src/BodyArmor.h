#pragma once

#include <cstdint>

// Armour that is part of a body rather than something to wear or carry: race skins, TNG's cover and
// genitals, SOS's schlongs. Decided from the record's flags and data, never its name, so a body mod's
// pieces stay out of Loot, Best currently held, outfits and gear lists. No game types, so
// tests/body-armor.cpp builds it on its own; main.cpp's IsBodyArmor reads the record into it.
namespace DovahHub::BodyArmor
{
    inline constexpr std::uint32_t kPelvisSecondarySlot = 1u << 22;  // biped slot 52, the body mods' slot

    struct Record
    {
        bool nonPlayable = false;   // the ARMO record's non-playable flag
        bool named = false;         // has a name the game would show
        bool hasModel = false;      // has at least one armour addon (a model of its own)
        std::uint32_t slots = 0;    // biped slot mask
        std::int32_t value = 0;
        float weight = 0.0f;
        float rating = 0.0f;
    };

    // Non-playable, nameless, with no model or no slot of its own, or only on slot 52 with no value,
    // weight or armour rating (a worthless slot-52 piece is a body part; underwear there has a price).
    inline bool IsBodyPart(const Record& a_record)
    {
        if (a_record.nonPlayable || !a_record.named || !a_record.hasModel || a_record.slots == 0) {
            return true;
        }
        return a_record.slots == kPelvisSecondarySlot && a_record.value <= 0 && !(a_record.weight > 0.0f) && !(a_record.rating > 0.0f);
    }
}
