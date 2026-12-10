#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>

// The world noticing your keepsakes (DKS-25): a person near one of your mounted trophies turns to look at it and says
// so, and a guard who sees you in a hold where your poster is up says they know your face. Pure: who may remark, how
// often, and which line; the plugin's Notice.cpp finds the people, turns their heads and shows the line.
namespace keepsakes::notice
{
    inline constexpr float  kTrophyReach = 350.0f;   // a person this close to a mounted trophy may remark on it
    inline constexpr float  kGuardReach = 700.0f;    // a guard this close to the player, who can see them
    inline constexpr double kGapSeconds = 45.0;      // at most one remark this often, anywhere
    inline constexpr double kOncePerDays = 1.0;      // and one per person per thing a game day

    // what was remarked on, for the cooldown: "trophy:<id>:<actor>", "poster:<hold>"
    std::string TrophyKey(std::uint32_t a_trophy, std::uint32_t a_actor);
    std::string PosterKey(std::string_view a_hold);

    class Cooldowns
    {
    public:
        // a remark may be made now: the gap since the last one has passed (real seconds), and this key wasn't
        // remarked on within a game day
        bool Ready(std::string_view a_key, double a_days, double a_seconds) const;
        void Made(std::string_view a_key, double a_days, double a_seconds);
        void Clear();  // another save is loading (SAVE-LEAK)

    private:
        std::map<std::string, double, std::less<>> _byKey;  // key -> game day remarked
        double                                     _last = -1e9;  // real seconds of the last remark
    };

    // a remark's catalogue key: on a trophy ({0} its name), on your arms on its plaque, or on your poster
    std::string_view TrophyLine(std::uint32_t a_seed, bool a_arms);
    inline constexpr std::string_view kPosterLine = "Hold on... I've seen your face on a poster.";
    inline constexpr std::string_view kSaid = "{0}: \"{1}\"";  // the corner notice: who, and what they said
}
