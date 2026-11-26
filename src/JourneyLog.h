#pragma once
// DHUB-195: the Journey log, a per-character timeline from the game's own events kept in the co-save, and its page
// (src/JourneyLog.cpp).
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>

#include "host/HostView.h"

namespace DovahHub::JourneyLog
{
    struct JourneyEntry
    {
        std::string kind; // level | location | quest | soul | dragon | skill
        std::string title;  // what it is about: the place, quest, dragon or skill, or the level reached
        std::string detail;
        std::string key;  // dedupe key for events that must only log once
        float days = 0.0f;
        std::string date;
        std::string location;
    };

    constexpr std::size_t kMaxJourneyEntries = 3000;
    // The log and what fell off its end; under g_journeyMutex (the co-save callbacks may run on another thread).
    extern std::mutex g_journeyMutex;
    extern std::deque<JourneyEntry> g_journey;
    extern std::uint32_t g_journeyDropped;

    void AddJourneyEntry(const char* kind, std::string title, std::string detail, std::string key);
    // The game's name for a skill, or "".
    const char* SkillName(RE::ActorValue skill);

    // The game events the log records (levels, places, souls, skills, quests). Registered at kDataLoaded.
    class JourneySink final :
        public RE::BSTEventSink<RE::LevelIncrease::Event>,
        public RE::BSTEventSink<RE::LocationDiscovery::Event>,
        public RE::BSTEventSink<RE::DragonSoulsGained::Event>,
        public RE::BSTEventSink<RE::SkillIncrease::Event>,
        public RE::BSTEventSink<RE::TESQuestStageEvent>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::LevelIncrease::Event* a_event, RE::BSTEventSource<RE::LevelIncrease::Event>*) override;
        RE::BSEventNotifyControl ProcessEvent(const RE::LocationDiscovery::Event* a_event, RE::BSTEventSource<RE::LocationDiscovery::Event>*) override;
        RE::BSEventNotifyControl ProcessEvent(const RE::DragonSoulsGained::Event* a_event, RE::BSTEventSource<RE::DragonSoulsGained::Event>*) override;
        RE::BSEventNotifyControl ProcessEvent(const RE::SkillIncrease::Event* a_event, RE::BSTEventSource<RE::SkillIncrease::Event>*) override;
        RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent* a_event, RE::BSTEventSource<RE::TESQuestStageEvent>*) override;
    };

    // Sends the log to the page.
    void RefreshJourney(Host::View::ViewHandle view);
}
