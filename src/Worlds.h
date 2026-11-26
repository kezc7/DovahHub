#pragma once
// DHUB-195: which world's map a worldspace goes on (src/Worlds.cpp). Game thread.

namespace DovahHub::Worlds
{
    // A walled city that uses its parent's land, LOD or map data goes on the parent's map; others are their own.
    RE::TESWorldSpace* RootWorld(RE::TESWorldSpace* world);
}
