#pragma once
#include "BiographyState.h"
#include <functional>
namespace RE { class TESForm; class TESQuest; enum class ActorValue; }
namespace SKSE { class SerializationInterface; }
namespace DovahHub::Biography
{
    inline constexpr std::uint32_t kRecord = 0x42494F47; // BIOG, independent version-1 co-save record
    struct Helpers {
        std::function<std::string(const RE::TESForm*)> key;
        std::function<std::string()> date;
        std::function<std::string(RE::TESQuest*,std::string_view)> questText;
        std::function<const char*(RE::ActorValue)> skill;
        // Current life facts (Family, Homes, Together, Milestones) and the game's totals for the
        // cover. Both run on the game thread.
        std::function<std::vector<LifeFact>()> life;
        std::function<Json()> totals;
        // A FormKey back to its form, to look a recorded quest up again.
        std::function<RE::TESForm*(std::string_view)> form;
    };
    void Configure(Helpers helpers, bool installed);
    // What counts as a real quest everywhere (Your Story, Together): one the player can see in the
    // journal, by a log entry or an objective on screen. Scene, dialogue and utility quests show neither.
    // Game thread.
    bool JournalVisible(RE::TESQuest* quest);
    // Another mod's moment (DovahHub_API.h AddStoryEvent). Accept: any thread, the checks that can be made
    // now; Ok means Tell will record it unless the story changes in between. Tell: game thread. a_date
    // formats a past day count in the game's calendar.
    enum class ModuleAnswer { Ok, Duplicate, Refused, NoSave };
    ModuleAnswer Accept(const ModuleMoment& moment);
    void Tell(ModuleMoment moment, const std::function<std::string(double)>& a_date);
    // Called on the game thread with each recorded event's id and kind.
    void OnRecorded(std::function<void(std::uint64_t, const std::string&)> callback);
    void SetReady(bool value);
    std::uint64_t Epoch();
    // DHUB-95: events that name a place (locationId), the newest `limit` of them, for the Map's Your Story layer.
    Json Located(std::size_t limit);
    Json Snapshot(const Json& query = Json::object());
    Json Entry(std::uint64_t id);  // one generated entry, for the cover picture's caption
    std::string Change(const Json& request);
    std::string Export(const Json& request);  // with "text", the Markdown the page wrote in its language
    // The whole story for the page to write in its language: chapters, each entry's date and words, and
    // how each was built ({s, t, a}, as the page learns keyed text).
    Json ExportBook(const Json& request);
    void Save(SKSE::SerializationInterface* serialization);
    void Load(SKSE::SerializationInterface* serialization, std::uint32_t version, std::uint32_t length);
    void Revert();
}
