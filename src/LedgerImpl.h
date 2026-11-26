#pragma once
// DHUB-195: the Ledger, where the gold goes (src/LedgerImpl.cpp). The rules are LedgerState.h's.
#include <cstdint>
#include <mutex>
#include <string>

#include "LedgerState.h"
#include "api/DovahHub_API.h"

namespace DovahHub::LedgerImpl
{
    extern std::mutex mutex;  // the state: the drain and the page on the game thread, the co-save on its own
    extern DovahHub::Ledger::State state;
    void Save(SKSE::SerializationInterface* a_intfc);
    void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length);
    void Revert();
    void AfterLoad();
    // From the wardrobe poll (game thread).
    void Tick();
    // The gold watcher, at kDataLoaded.
    void Register();
    // An add-on's entry (the module API's AddLedgerEntry).
    DOVAHHUB_API::Result Accept(const std::string& a_module, const char* a_json);
}

namespace DovahHub
{
    // Page: dovahhubLedgerGet and dovahhubLedgerChange.
    void OnWebLedgerGet(const char* a_payload);
    void OnWebLedgerChange(const char* a_payload);
}
