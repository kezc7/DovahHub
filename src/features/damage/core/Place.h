#pragma once

#include <string>
#include <string_view>

// DDA-22: the name a fight's place is given, kept free of the game so the order can be tested. The game side
// (src/FightLog.cpp) looks the facts up once, when a fight starts, and the name is stored with the fight, so a
// later load order change doesn't rename old fights.
namespace dovah::core
{
    // what the game tells of where the player is
    struct PlaceFacts
    {
        std::string location;  // the current location's name (BGSLocation)
        std::string cell;      // the cell's own name
        std::string marker;    // the nearest map marker's name, in the same worldspace
        std::string hold;      // the hold the location or that marker lies in
        std::string world;     // the worldspace's name
        bool tamriel{};        // the worldspace is Tamriel, whose name ("Skyrim") says nothing about the place
    };

    // the phrases, already in the chosen language: {0} the marker, {1} the hold (or the worldspace outside Tamriel)
    struct PlaceWords
    {
        std::string_view nearBoth;  // "Near {0}, {1}" (not "near": <windows.h> defines that as nothing, and DovahHub's pch has it)
        std::string_view nearOnly;  // "Near {0}", when nothing names the region
        std::string_view wilds;     // "Wilds of {0}"
    };

    // The first of these that exists:
    //   1. the location's name;
    //   2. the cell's own name;
    //   3. "Near <marker>, <hold>" (outside Tamriel, the worldspace in place of the hold; "Near <marker>" with
    //      neither);
    //   4. "Wilds of <hold>", or the worldspace's name outside Tamriel ("Solstheim");
    //   5. empty: the page shows "Unknown place" in its own language. Never "Somewhere".
    [[nodiscard]] std::string PlaceName(const PlaceFacts& facts, const PlaceWords& words);
}
