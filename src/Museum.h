#pragma once
// DHUB-195: Legacy of the Dragonborn's museum markers and the Museum tab (src/Museum.cpp).
#include <string>
#include <unordered_map>

namespace DovahHub::Museum
{
    // A copy of DovahHubSettings::museumMarkers, set when the settings load or change (game thread).
    extern bool g_museumMarkers;

    enum class MuseumLookup
    {
        kNotSearched,
        kFound,
        kNotFound
    };
    extern MuseumLookup g_museumLookup;

    using MuseumStates = std::unordered_map<RE::FormID, const char*>;

    // At kPostLoadGame and kNewGame: search again after the next load.
    void ResetMuseumLists();
    // Finds Legacy's three lists once a load's scripts are bound.
    void FindMuseumLists();
    // FormID -> state map per snapshot; empty when markers are off or the lists weren't found.
    MuseumStates BuildMuseumStates();
    // The row's "museum" value: "needed", "found", "displayed" or null.
    std::string MuseumStateJson(const MuseumStates& states, RE::FormID id);
    // Page calls.
    void OnWebGetMuseum(const char*);
    void OnWebMuseumPage(const char* a_payload);
}
