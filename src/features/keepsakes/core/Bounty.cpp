#include "core/Bounty.h"

#include <algorithm>

#include "core/CoSave.h"

namespace keepsakes::bounty
{
    std::string_view Heading(Tier a_tier, bool a_female)
    {
        switch (a_tier) {
        case Tier::Wanted: return a_female ? "Wanted#woman" : "Wanted";
        case Tier::DeadOrAlive: return a_female ? "Wanted, dead or alive#woman" : "Wanted, dead or alive";
        case Tier::Murder: return a_female ? "Wanted for murder#woman" : "Wanted for murder";
        default: return "";
        }
    }

    std::string_view Name(Tier a_tier)
    {
        switch (a_tier) {
        case Tier::Wanted: return "wanted";
        case Tier::DeadOrAlive: return "dead or alive";
        case Tier::Murder: return "murder";
        default: return "none";
        }
    }

    Tier TierFor(std::int32_t a_total, bool a_murder, const Settings& a_settings)
    {
        if (a_total <= 0) return Tier::None;
        if (a_murder) return Tier::Murder;
        if (a_total >= static_cast<std::int32_t>(a_settings.posterDeadOrAlive)) return Tier::DeadOrAlive;
        if (a_total >= static_cast<std::int32_t>(a_settings.posterWanted)) return Tier::Wanted;
        return Tier::None;
    }

    Hold& Table::Get(std::string_view a_hold)
    {
        const auto it = std::ranges::find(_holds, a_hold, &Hold::key);
        if (it != _holds.end()) return *it;
        _holds.push_back({ std::string(a_hold) });
        return _holds.back();
    }

    const Hold* Table::Find(std::string_view a_hold) const
    {
        const auto it = std::ranges::find(_holds, a_hold, &Hold::key);
        return it == _holds.end() ? nullptr : &*it;
    }

    std::optional<Change> Table::Observe(std::string_view a_hold, std::int32_t a_violent, std::int32_t a_nonviolent, bool a_killedJustNow,
        std::int32_t a_murderFine, const Settings& a_settings, double a_now)
    {
        auto&      h = Get(a_hold);
        a_violent = std::max(0, a_violent);
        a_nonviolent = std::max(0, a_nonviolent);
        bool       murderSeen = false;
        if (a_killedJustNow && a_violent - h.violent >= std::max(1, a_murderFine)) {
            murderSeen = !h.murder;
            h.murder = true;
        }
        h.violent = a_violent;
        h.nonviolent = a_nonviolent;
        if (h.total() == 0) h.murder = false;  // paid, served or pardoned: the slate is clean
        const auto to = TierFor(h.total(), h.murder, a_settings);
        if (to == h.tier) return std::nullopt;
        Change c{ h.key, h.tier, to, h.total(), murderSeen };
        h.tier = to;
        h.since = a_now;
        return c;
    }

    std::vector<Change> Table::Reapply(const Settings& a_settings, double a_now)
    {
        std::vector<Change> out;
        for (auto& h : _holds) {
            const auto to = TierFor(h.total(), h.murder, a_settings);
            if (to == h.tier) continue;
            out.push_back({ h.key, h.tier, to, h.total(), false });
            h.tier = to;
            h.since = a_now;
        }
        return out;
    }

    std::vector<std::uint8_t> Table::Write() const
    {
        cosave::Writer w;
        w.U32(static_cast<std::uint32_t>(_holds.size()));
        for (const auto& h : _holds) {
            w.Str(h.key);
            w.U32(static_cast<std::uint32_t>(h.violent));
            w.U32(static_cast<std::uint32_t>(h.nonviolent));
            w.U8(h.murder ? 1 : 0);
            w.U8(static_cast<std::uint8_t>(h.tier));
            w.F64(h.since);
        }
        return w.Bytes();
    }

    bool Table::Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version == 0 || a_version > kVersion) return false;
        cosave::Reader    r(a_bytes);
        std::uint32_t     count = 0;
        std::vector<Hold> holds;
        if (!r.U32(count) || count > 1000) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            Hold          h;
            std::uint32_t violent, nonviolent;
            std::uint8_t  murder, tier;
            if (!r.Str(h.key) || !r.U32(violent) || !r.U32(nonviolent) || !r.U8(murder) || !r.U8(tier) || !r.F64(h.since)) return false;
            h.violent = static_cast<std::int32_t>(violent);
            h.nonviolent = static_cast<std::int32_t>(nonviolent);
            h.murder = murder != 0;
            h.tier = tier <= 3 ? static_cast<Tier>(tier) : Tier::None;
            holds.push_back(std::move(h));
        }
        _holds = std::move(holds);
        return true;
    }
}
