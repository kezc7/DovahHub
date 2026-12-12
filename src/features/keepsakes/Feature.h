#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "api/DovahDamage_API.h"
#include "api/DovahHeraldry_API.h"

namespace SKSE
{
    class SerializationInterface;
}

// DHUB-217: the Keepsakes feature's start, its save messages and its co-save records, called by DovahHub
// (src/FeatureHost.cpp) in place of DovahHub Keepsakes' own SKSEPlugin_Load, message listener and serialization
// callbacks. Off by default (the player's decision 10: no row on Settings > Features yet; DovahHub.ini [Features]
// Keepsakes=true turns it on). Off, nothing is installed: no sinks, threads or hooks, no module, no API; its records
// still load and save as data (Saves.h says when).
namespace keepsakes::feature
{
    // kPostLoad, once: whether it runs this session (the switch, and no old DovahHubKeepsakes.dll). From then on
    // DovahHubKeepsakes_RequestApi answers only while it does.
    void Decide(bool a_on);
    [[nodiscard]] bool Decided() noexcept;
    [[nodiscard]] bool On() noexcept;

    // kPostLoad, once, on or off, after Decide: the co-save records (data), and while it runs its settings from a_ini
    // (DovahHub-Keepsakes.ini)
    void Register();
    void LoadSettings(const std::filesystem::path& a_ini);

    // kDataLoaded, once, when on: what DovahHub Keepsakes' kDataLoaded did
    void Start();
    [[nodiscard]] bool Started() noexcept;

    // The save messages, on or off (the records are forgotten and read either way). a_loaded: kPostLoadGame's data.
    void OnPreLoadGame();
    void OnPostLoadGame(bool a_loaded);
    void OnNewGame();

    // DovahHub's co-save ('WYFR'): a record of Keepsakes', its save, the end of a load, and the revert
    [[nodiscard]] bool OwnsRecord(std::uint32_t a_type);
    void Save(SKSE::SerializationInterface* a_intfc);
    void LoadRecord(std::uint32_t a_type, std::uint32_t a_version, const std::vector<std::uint8_t>& a_bytes);
    void FinishLoad(const SKSE::SerializationInterface* a_intfc);
    void Revert();

    // told in-process by DovahHub, in place of the listeners DovahHub Keepsakes had on "DovahHub" and "DovahHeraldry":
    // DovahHub's kMsgStoryEvent, and Heraldry's kMsgTextureReady. Any thread; nothing unless it started.
    void StoryEvent(const std::string& a_json);
    void HeraldryTextureReady(const std::string& a_json);

    // Heraldry's and Damage's tables: DovahHub's own, in-process, while that feature runs; while its old DLL is what's
    // installed, that DLL's; else nullptr
    const DOVAHHERALDRY_API::DovahHeraldryApi1* HeraldryApi();
    const DOVAHDAMAGE_API::DovahDamageApi1*     DamageApi();
}
