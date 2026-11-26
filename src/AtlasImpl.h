#pragma once
// DHUB-195: the Map's layers and the trail (src/AtlasImpl.cpp). The rules are AtlasState.h's.
#include <cstdint>
#include <mutex>
#include <string>

#include "AtlasState.h"

namespace DovahHub::AtlasImpl
{
    extern std::mutex mutex;  // the game thread and the co-save
    extern DovahHub::Atlas::State state;
    // From the wardrobe poll (game thread): a sample of the player's position every 3 seconds outdoors.
    void Tick();
    // The pins for a world as JSON (the module API and the page).
    std::string PinsJson(std::string a_world);
    void NoteKill(RE::Actor* a_victim);  // DHUB-98
    // A page request: a world's layers, or a change to them (game thread).
    void Change(const std::string& a_payload);
    void Save(SKSE::SerializationInterface* a_intfc);
    void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
    void Revert();
    void AfterLoad();
}

namespace DovahHub
{
    // Page: dovahhubAtlasGet and dovahhubAtlasChange.
    void OnWebAtlasGet(const char* a_payload);
    void OnWebAtlasChange(const char* a_payload);
}
