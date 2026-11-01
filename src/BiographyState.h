#pragma once
#include "third_party/nlohmann/json.hpp"
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace DovahHub::Biography
{
    using Json = nlohmann::json;
    inline constexpr std::size_t kMaxEvents = 4096;
    inline constexpr std::size_t kMaxBytes = 8 * 1024 * 1024;
    // All is the saved mask; it stays at 15 so older builds can still read the record.
    // Life events (marriage, family, homes, companions, milestones) are always recorded.
    enum Category : unsigned { Progress = 1, Quests = 2, Exploration = 4, Combat = 8, All = 15, Life = 16 };
    struct Options {
        // Recording is on unless the player turned it off (chosen).
        bool enabled = true, chosen = false, detailed = false, notifications = false, chapters = true, dates = true;
        unsigned categories = All;
        std::string perspective = "first";
    };
    struct Event {
        std::uint64_t id = 0;
        std::string kind, key, subjectId, subject, race, affiliation, detail, source, questClass = "unknown";
        std::string locationId, location, region, date;
        double days = 0;
        unsigned value = 0;
    };
    enum class QuestClass : std::uint8_t { Unknown, PlayerFacing, Radiant, Background, Technical };
    struct QuestEvidence {
        bool hasDisplayName = false;
        bool journalVisible = false;  // a journal entry or a displayed objective
        bool storyManager = false;
        bool excludedFromExport = false;
        int questType = 0;
    };
    // A fact about the player's life read from another tab (Family, Homes, Together, Milestones).
    // Facts already true when the story starts are remembered silently; new ones become events.
    struct LifeFact {
        std::string key, kind, subject, subjectId, detail, date, place;
        double days = -1;  // when it happened, if the other tab knows; otherwise now
        unsigned value = 0;
    };
    inline constexpr std::size_t kMaxKnown = 1024;
    unsigned CategoryOf(std::string_view kind);

    // Moments other mods send (DovahHub_API.h AddStoryEvent). Saved as "milestone" events, which every
    // build reads, with "module:<id>:<kind>" in source (":line" after it when detail is the module's own
    // line), so a save keeps its story if DovahHub goes back a version.
    inline constexpr std::size_t kMaxModuleEventBytes = 4096;
    struct ModuleMoment {
        std::string module, kind;  // the module's id; one of the kinds below
        Event event;               // kind "milestone", source, key, subject, detail and value filled in
        double days = -1;          // when it happened, if the module said; otherwise now
        bool photo = false;
    };
    // The kinds a module may send and the story category each follows; 0 for anything else.
    unsigned ModuleCategory(std::string_view kind);
    // Checks a module's event JSON. Empty with *why set when it can't be told.
    std::optional<ModuleMoment> ReadModuleMoment(std::string_view module, std::string_view json, std::string* why);
    bool IsModuleEvent(const Event& event);
    std::string ModuleKindOf(const Event& event);  // "" for DovahHub's own events
    std::string ModuleIdOf(const Event& event);
    QuestClass ClassifyQuest(const QuestEvidence& evidence);
    std::string QuestClassName(QuestClass classification);
    QuestClass QuestClassFromName(std::string_view name);
    bool IsHiddenQuest(QuestClass classification);
    std::string NaturalQuestName(std::string_view displayName);
    Json EventJson(const Event& event);
    Json OptionsJson(const Options& options);
    bool ReadOptions(const Json& data, Options& options);
    class Store {
    public:
        Options options;
        std::vector<Event> events;
        std::uint64_t dropped = 0, revision = 0, generation = 0;
        std::set<std::string> known;  // life facts already in the story (or there before it began)
        bool baselined = false;
        bool Record(Event event);
        std::vector<Event> Notice(const std::vector<LifeFact>& facts);
        std::string Encode() const;
        bool Decode(std::string_view data);
        void Clear();
    private:
        std::size_t encodedBytes = 4096; // Reserved envelope/options space; updated per event, never by rescanning.
        std::unordered_set<std::string> keys;
        std::unordered_map<std::string, std::string> questStatus;
        std::unordered_map<std::string, std::uint64_t> questCycle;
        void Index(const Event& event);
    };
    std::string Narrate(const Event& event, std::string_view perspective, std::string_view name);
    // Tells a run of discoveries as one passage.
    std::string NarrateTravel(const std::vector<std::string>& places, std::string_view where, std::string_view perspective, std::string_view name);
    // A chapter takes its title from its biggest moment.
    int Rank(const Event& event);
    std::string Title(const Event& event);
    // Append-only generated book; rebuild only after load or a narration-setting change.
    class Book {
    public:
        void Sync(const Store& store, std::string_view name);
        const Json& Chapters() const { return chapters; }
        const Json& Entries() const { return entries; }
        const Json& People() const { return people; }
        const Json& Places() const { return places; }
        const Json& Counts() const { return counts; }
        std::string Markdown(const Store& store, std::string_view name) const;
        void Clear();
    private:
        Json chapters = Json::array();
        Json entries = Json::array(), people = Json::array(), places = Json::array(), counts = Json::object();
        std::unordered_map<std::string,std::size_t> personIndex, placeIndex;
        std::size_t processed = 0;
        std::uint64_t generation = UINT64_MAX;
        std::string perspective, character;
        bool automatic = true;
    };
}
