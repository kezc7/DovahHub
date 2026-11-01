// Body-part armour (BodyArmor.h): what never shows as loot, gear or an outfit piece. Records as TNG
// ships them (TheNewGentleman.esp): the cover is non-playable; the genitals are playable, slot 52 only,
// worth nothing; the skins have no slot and no name.
#include "BodyArmor.h"

#include <iostream>
#include <stdexcept>

using DovahHub::BodyArmor::IsBodyPart;
using DovahHub::BodyArmor::kPelvisSecondarySlot;
using DovahHub::BodyArmor::Record;

namespace
{
    int g_checks = 0;
    void Check(bool a_ok, const char* a_label)
    {
        if (!a_ok) {
            throw std::runtime_error(a_label);
        }
        ++g_checks;
    }
}

int main()
{
    try {
        // Iron Armor: playable, named, a model, the body slot, a price, weight and rating.
        const Record iron{ false, true, true, 1u << 2, 125, 30.0f, 25.0f };
        Check(!IsBodyPart(iron), "ordinary armour shows");

        Record cover = iron;
        cover.nonPlayable = true;
        Check(IsBodyPart(cover), "a non-playable armour never shows");
        Check(IsBodyPart({ true, true, true, kPelvisSecondarySlot, 0, 0.0f, 0.0f }), "TNG's cover");
        Check(IsBodyPart({ false, true, true, kPelvisSecondarySlot, 0, 0.0f, 0.0f }), "TNG's genitals: slot 52 only, worth nothing");
        Check(IsBodyPart({ false, false, false, 0, 0, 0.0f, 0.0f }), "a race skin: no name, slot or model");

        Record unnamed = iron;
        unnamed.named = false;
        Check(IsBodyPart(unnamed), "no name");
        Record modelless = iron;
        modelless.hasModel = false;
        Check(IsBodyPart(modelless), "no model of its own");
        Record slotless = iron;
        slotless.slots = 0;
        Check(IsBodyPart(slotless), "no slot of its own");

        // Slot 52 with a price, a weight or a rating is something to wear.
        Check(!IsBodyPart({ false, true, true, kPelvisSecondarySlot, 5, 0.0f, 0.0f }), "slot-52 underwear with a price");
        Check(!IsBodyPart({ false, true, true, kPelvisSecondarySlot, 0, 0.5f, 0.0f }), "slot-52 piece with weight");
        Check(!IsBodyPart({ false, true, true, kPelvisSecondarySlot | (1u << 2), 0, 0.0f, 0.0f }), "worthless clothing on the body slot as well");
        // Jewellery and clothes worth nothing on ordinary slots still show.
        Check(!IsBodyPart({ false, true, true, 1u << 5, 0, 0.0f, 0.0f }), "a worthless amulet");
    } catch (const std::exception& error) {
        std::cerr << "FAIL body armour: " << error.what() << '\n';
        return 1;
    }
    std::cout << "PASS body armour: " << g_checks << " checks (non-playable, nameless, modelless, slotless, worthless slot 52)\n";
    return 0;
}
