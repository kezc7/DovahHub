#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Settings.h"

// Bounty tiers per hold (DKS-6): what each hold's crime gold means for its wanted posters. Pure; the plugin reads the
// gold from the game and hands it in.
//
// The game keeps a violent and a non-violent sum per hold, but not what the crimes were. A murder is told by its fine:
// the violent sum jumping by at least the hold's murder fine (1000 by default) while the player had just killed
// someone. A murder bounty stays a murder bounty until the bounty is cleared.
namespace keepsakes::bounty
{
    enum class Tier : std::uint8_t
    {
        None = 0,
        Wanted = 1,       // "Wanted"
        DeadOrAlive = 2,  // "Wanted, dead or alive"
        Murder = 3,       // "Wanted for murder"
    };

    // the poster's heading, a catalogue key; "" for None. The words differ for a woman in some languages
    // ("Recherchée"), so a woman's poster has headings of its own ("Wanted#woman").
    std::string_view Heading(Tier a_tier, bool a_female = false);
    std::string_view Name(Tier a_tier);  // for the log: "none", "wanted", "dead or alive", "murder"

    Tier TierFor(std::int32_t a_total, bool a_murder, const Settings& a_settings);

    struct Hold
    {
        std::string   key;              // our name for the hold: "Whiterun", "Rift", ...
        std::int32_t  violent = 0;
        std::int32_t  nonviolent = 0;
        bool          murder = false;
        Tier          tier = Tier::None;
        double        since = 0;        // game days passed when this tier was reached
        std::int32_t  total() const { return violent + nonviolent; }
    };

    struct Change
    {
        std::string  hold;
        Tier         from = Tier::None, to = Tier::None;
        std::int32_t total = 0;
        bool         murderSeen = false;  // this reading is the one that told a murder
    };

    class Table
    {
    public:
        static constexpr std::uint32_t kVersion = 1;

        // One reading of a hold's gold. a_killedJustNow: the player killed someone in the last half minute.
        // a_murderFine: the hold's murder fine. Returns the change when the hold's tier moved.
        std::optional<Change> Observe(std::string_view a_hold, std::int32_t a_violent, std::int32_t a_nonviolent, bool a_killedJustNow,
            std::int32_t a_murderFine, const Settings& a_settings, double a_now);

        // the settings changed: every hold's tier again from its gold. The changes, in hold order.
        std::vector<Change> Reapply(const Settings& a_settings, double a_now);

        const Hold*              Find(std::string_view a_hold) const;
        const std::vector<Hold>& Holds() const { return _holds; }
        void                     Clear() { _holds.clear(); }

        std::vector<std::uint8_t> Write() const;
        bool                      Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version);

    private:
        Hold&             Get(std::string_view a_hold);
        std::vector<Hold> _holds;
    };
}
