#include "core/heraldry/Earned.h"

#include <algorithm>

namespace dovah::heraldry
{
    namespace
    {
        constexpr std::string_view kGrants[] = { "dragon", "sovngarde", "thane-haafingar", "thane-reach", "thane-whiterun", "thane-eastmarch", "thane-rift",
                                                 "thane-pale", "thane-falkreath", "thane-hjaalmarch", "thane-winterhold", "arch-mage", "harbinger", "guild-master",
                                                 "listener", "foal", "reclamator" };
        static_assert(std::size(kGrants) == static_cast<std::size_t>(Grant::kCount));
        constexpr int              kFirstThane = static_cast<int>(Grant::ThaneHaafingar);
        static_assert(static_cast<int>(Grant::ThaneWinterhold) - kFirstThane + 1 == static_cast<int>(Hold::kCount));
        static_assert(std::size(kGrants) == static_cast<std::size_t>(Grant::kCount));
    }

    std::string_view Name(Grant a_grant) { return kGrants[static_cast<int>(a_grant)]; }

    Grant ThaneOf(Hold a_hold) { return static_cast<Grant>(kFirstThane + static_cast<int>(a_hold)); }

    std::span<const OfficeRecord> OfficeRecords()
    {
        static constexpr OfficeRecord kRecords[] = {
            { Grant::ArchMage, 0x103372, 0 },     // CollegeofWinterholdArchMageFaction
            { Grant::Harbinger, 0x1070DD, 0 },    // CompanionsHarbingerFaction
            { Grant::GuildMaster, 0, 0xD7D69 },   // TGLeadership
            { Grant::Listener, 0, 0x1EA53 },      // DB04
        };
        return kRecords;
    }

    bool IsOffice(Grant a_grant) { return a_grant >= Grant::ArchMage && a_grant <= Grant::Listener; }

    std::span<const ThaneRecord> ThaneRecords()
    {
        static constexpr ThaneRecord kRecords[] = {
            { Hold::Haafingar, "::HaafingarImpGetOutofJail_var", "::HaafingarSonsGetOutofJail_var" },
            { Hold::Reach, "::ReachImpGetOutofJail_var", "::ReachSonsGetOutofJail_var" },
            { Hold::Whiterun, "::WhiterunImpGetOutofJail_var", "::WhiterunSonsGetOutofJail_var" },
            { Hold::Eastmarch, "::EastmarchImpGetOutofJail_var", "::EastmarchSonsGetOutofJail_var" },
            { Hold::Rift, "::RiftImpGetoutofJail_var", "::RiftSonsGetOutofJail_var" },
            { Hold::Pale, "::PaleImpGetOutofJail_var", "::PaleSonsGetOutofJail_var" },
            { Hold::Falkreath, "::FalkreathImpGetOutofJail_var", "::FalkreathSonsGetOutofJail_var" },
            { Hold::Hjaalmarch, "::HjaalmarchImpGetOutofJail_var", "::HjaalmarchSonsGetOutofJail_var" },
            { Hold::Winterhold, "::WinterholdImpGetOutofJail_var", "::WinterholdSonsGetOutofJail_var" },
        };
        static_assert(std::size(kRecords) == static_cast<std::size_t>(Hold::kCount));
        return kRecords;
    }

    std::optional<Hold> HoldOf(Grant a_grant)
    {
        const int at = static_cast<int>(a_grant) - kFirstThane;
        if (at < 0 || at >= static_cast<int>(Hold::kCount)) return std::nullopt;
        return static_cast<Hold>(at);
    }

    std::vector<std::uint8_t> Earned::Write() const
    {
        std::vector<std::uint8_t> out;
        for (const auto value : { bits, answered })
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
        return out;
    }

    bool Earned::Read(std::span<const std::uint8_t> a_bytes, std::uint32_t a_version)
    {
        bits = answered = 0;
        if (!((a_version == 1 && a_bytes.size() == 4) || (a_version == kFormatVersion && a_bytes.size() == 8))) return false;
        const auto word = [&](std::size_t a_at) {
            std::uint32_t read = 0;
            for (std::size_t i = 0; i < 4; ++i) read |= static_cast<std::uint32_t>(a_bytes[a_at + i]) << (8 * i);
            return read & ((1u << static_cast<int>(Grant::kCount)) - 1u);
        };
        bits = word(0);
        if (a_version == kFormatVersion) answered = word(4);
        return true;
    }

    bool OffersCanton(Grant a_grant) { return a_grant == Grant::Dragon || HoldOf(a_grant).has_value(); }

    std::optional<Grant> NextOffer(const Earned& a_earned, const Arms& a_arms)
    {
        for (int g = 0; g < static_cast<int>(Grant::kCount); ++g) {
            const auto grant = static_cast<Grant>(g);
            if (!OffersCanton(grant) || !a_earned.Has(grant) || a_earned.Answered(grant)) continue;
            const auto hold = HoldOf(grant);
            const bool borne = hold ? a_arms.thane == hold : a_arms.augmentation.has_value();  // the whole dragon or its head
            if (!borne) return grant;
        }
        return std::nullopt;
    }

    Arms WithCanton(Arms a_arms, Grant a_grant)
    {
        std::erase_if(a_arms.ordinaries, [](const Ordinary& o) { return o.type == OrdinaryType::Canton; });
        a_arms.thane.reset();
        a_arms.augmentation.reset();
        if (const auto hold = HoldOf(a_grant)) a_arms.thane = *hold;
        else if (a_grant == Grant::Dragon) a_arms.augmentation = Augmentation::Dragon;
        return a_arms;
    }

    std::optional<Grant> GrantFor(Charge a_charge)
    {
        if (a_charge == Charge::Dragon) return Grant::Dragon;
        if (a_charge == Charge::Sun) return Grant::Sovngarde;  // the sun's rays, for the hall of the dead
        // DHR-20, guild offices
        if (a_charge == Charge::Eye) return Grant::ArchMage;
        if (a_charge == Charge::BattleAxe) return Grant::Harbinger;
        if (a_charge == Charge::Lozenge) return Grant::GuildMaster;
        if (a_charge == Charge::Hand) return Grant::Listener;
        if (a_charge == Charge::Cogwheel) return Grant::Reclamator;  // DHR-20, sibling deeds
        return std::nullopt;
    }

    std::vector<Grant> Missing(const Arms& a_arms, const Earned& a_earned)
    {
        std::vector<Grant> out;
        for (const auto& g : a_arms.groups) {
            for (const auto charge : { std::optional(g.charge), g.holding }) {
                if (!charge) continue;
                const auto grant = GrantFor(*charge);
                if (grant && !a_earned.Has(*grant) && std::ranges::find(out, *grant) == out.end()) out.push_back(*grant);
            }
            // DHR-20, sibling deeds: the horse walking, standing, sitting or lying waits for a foal; rearing is open
            if (g.charge == Charge::HorseRampant && g.pack.empty() && g.posture != Posture::Rampant && !a_earned.Has(Grant::Foal) &&
                std::ranges::find(out, Grant::Foal) == out.end())
                out.push_back(Grant::Foal);
        }
        // DHR-20, guild offices: a crest is a charge too
        if (const auto crest = a_arms.achievement.crest)
            if (const auto grant = GrantFor(*crest); grant && !a_earned.Has(*grant) && std::ranges::find(out, *grant) == out.end()) out.push_back(*grant);
        if (a_arms.thane && !a_earned.Has(ThaneOf(*a_arms.thane))) out.push_back(ThaneOf(*a_arms.thane));
        if (a_arms.augmentation && !a_earned.Has(Grant::Dragon) && std::ranges::find(out, Grant::Dragon) == out.end())
            out.push_back(Grant::Dragon);
        std::ranges::sort(out);
        return out;
    }

    std::vector<Charge> Barred(const Earned& a_earned)
    {
        std::vector<Charge> out;
        for (int i = 0; i < static_cast<int>(Charge::kCount); ++i) {
            const auto grant = GrantFor(static_cast<Charge>(i));
            if (grant && !a_earned.Has(*grant)) out.push_back(static_cast<Charge>(i));
        }
        return out;
    }
}
