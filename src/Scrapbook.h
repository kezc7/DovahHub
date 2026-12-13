#pragma once
#include "third_party/nlohmann/json.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace SKSE { class SerializationInterface; }

// Scrapbook: a picture of the game at Your Story's big moments (a dragon falls, a quest ends, a
// place is discovered, a level milestone), shown beside that entry. The frame is copied before
// the HUD is drawn, shrunk to 1280 wide and saved as a JPEG in the page's story-photos folder;
// the co-save keeps which picture goes with which moment.
namespace DovahHub::Scrapbook
{
    inline constexpr std::uint32_t kRecord = 0x53435250;  // SCRP
    inline constexpr std::uint32_t kVersion = 1;
    inline constexpr const char* kFolder = "story-photos";

    struct Helpers
    {
        std::function<std::filesystem::path()> folder;  // DovahHub's pictures folder (DHUB-239: SKSE/Plugins/DovahHub/pictures)
        std::function<bool()> busy;                      // DovahHub is open
    };
    void Configure(Helpers helpers);  // kDataLoaded: also registers the snapshot menu
    void SetReady(bool ready);
    void Moment(std::uint64_t eventId, const std::string& kind);  // game thread, from Your Story
    void Decorate(nlohmann::json& snapshot);  // adds "photo" to the story rows that have one
    bool Enabled();
    void SetEnabled(bool on);
    bool Remove(std::uint64_t eventId);
    void Save(SKSE::SerializationInterface* intfc);
    void Load(SKSE::SerializationInterface* intfc, std::uint32_t version, std::uint32_t length);
    void Revert();
    // This playthrough's own 16-hex token, made on first use and kept in the co-save: names files that
    // belong to one character (its story pictures, the player's card picture). Any thread.
    std::string PlaythroughToken();
}
