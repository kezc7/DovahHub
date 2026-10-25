#include "pch.h"
#include "VanillaStats.h"

namespace DovahHub::VanillaStats
{
    Snapshot Read()
    {
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded()) {
            return { false, "Load a save to view this character's stats.", {} };
        }
        // MiscStatManager lives in the EXE's data (not behind a pointer): Address Library ID 400662,
        // the same address SKSE uses. Collect() rejects a table that doesn't look right.
        const REL::Relocation<const Table*> table{ REL::ID(400662) };
        return Collect(*table.get());
    }
}
