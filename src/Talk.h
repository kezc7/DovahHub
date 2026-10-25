#pragma once
#include "TalkState.h"
#include <functional>
#include <string>

namespace RE { class TESForm; }
namespace SKSE { class SerializationInterface; }

// Lines named NPCs say, read from the subtitles as they're spoken and kept per person.
namespace DovahHub::Talk
{
    struct Helpers
    {
        std::function<std::string(const RE::TESForm*)> key;  // "Plugin|ID", as the People tab uses
        std::function<std::string()> date;
    };
    void Configure(Helpers helpers);  // kDataLoaded: also starts listening
    void SetReady(bool ready);
    Json Snapshot(const std::string& key);  // game thread
    Json Quote(const std::string& quest, double days);  // null when there's none
    void Save(SKSE::SerializationInterface* intfc);
    void Load(SKSE::SerializationInterface* intfc, std::uint32_t version, std::uint32_t length);
    void Revert();
}
