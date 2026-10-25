#pragma once
#include "FamilyState.h"

namespace SKSE { class SerializationInterface; }
namespace DovahHub::Family
{
    constexpr std::uint32_t kRecord = 0x46414D59; // FAMY, independent of existing co-save records
    nlohmann::json Snapshot(bool quiet = false);  // quiet: Your Story's checks, not logged
    nlohmann::json Search(std::string_view query);
    std::string Change(std::string_view payload);
    void Save(SKSE::SerializationInterface* serialization);
    void Load(SKSE::SerializationInterface* serialization, std::uint32_t version, std::uint32_t length);
    void Revert();
}
