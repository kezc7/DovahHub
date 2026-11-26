#include "pch.h"
#include "Worlds.h"

// DHUB-195: moved from main.cpp's hub/Map.inc as it was, into a translation unit of its own.
namespace DovahHub::Worlds
{
    // A child worldspace using its parent's landscape, LOD or map data (the walled cities) shares
    // the parent's coordinates, so it goes on the parent's map. Markarth's city only borrows the
    // map data, which is also what puts it on the game's world map. The depth cap guards loops.
    RE::TESWorldSpace* RootWorld(RE::TESWorldSpace* world)
    {
        for (int depth = 0; world && world->parentWorld && depth < 8; ++depth) {
            if (!world->parentUseFlags.any(RE::TESWorldSpace::ParentUseFlag::kUseLandData,
                                           RE::TESWorldSpace::ParentUseFlag::kUseLODData,
                                           RE::TESWorldSpace::ParentUseFlag::kUseMapData)) {
                break;
            }
            world = world->parentWorld;
        }
        return world;
    }
}
