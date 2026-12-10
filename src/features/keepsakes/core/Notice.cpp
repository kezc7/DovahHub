#include "core/Notice.h"

#include <format>

namespace keepsakes::notice
{
    std::string TrophyKey(std::uint32_t a_trophy, std::uint32_t a_actor) { return std::format("trophy:{}:{:08X}", a_trophy, a_actor); }

    std::string PosterKey(std::string_view a_hold) { return "poster:" + std::string(a_hold); }

    bool Cooldowns::Ready(std::string_view a_key, double a_days, double a_seconds) const
    {
        if (a_seconds - _last < kGapSeconds) return false;
        const auto it = _byKey.find(a_key);
        return it == _byKey.end() || a_days - it->second >= kOncePerDays;
    }

    void Cooldowns::Made(std::string_view a_key, double a_days, double a_seconds)
    {
        _byKey[std::string(a_key)] = a_days;
        _last = a_seconds;
    }

    void Cooldowns::Clear()
    {
        _byKey.clear();
        _last = -1e9;
    }

    std::string_view TrophyLine(std::uint32_t a_seed, bool a_arms)
    {
        // the arms line one time in three when the plaque bears them
        if (a_arms && a_seed % 3 == 0) return "Your arms, on the wall. Very grand.";
        return a_seed % 2 ? "{0}... it still looks ready to bite." : "{0}... did you take that yourself?";
    }
}
