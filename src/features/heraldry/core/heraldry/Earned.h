#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "core/heraldry/Arms.h"

// DHR-20: earned heraldry (docs/DESIGN.md §9). Some parts are earned in play: with the Unlocks setting on, a part is
// offered only once its deed is done; off, everything is open from the start. A grant never changes anyone's arms; it
// opens the part, and arms that already bear it keep it. Grants are kept per save. Appended only: the record keeps
// each grant as a bit by its place here.
namespace dovah::heraldry
{
    // Dragon: the first dragon soul taken. Sovngarde (DHR-20, part 2): Sovngarde walked in, which opens the sun.
    // Thane* (DHR-20, thanes): made Thane of a hold, which opens that hold's canton; in the order of Hold.
    // The guilds' offices (DHR-20, guild offices): Arch-Mage opens the eye with rays, Harbinger the battle-axe, Guild
    // Master the lozenge over a ring, Listener the open hand.
    enum class Grant : std::uint8_t { Dragon, Sovngarde, ThaneHaafingar, ThaneReach, ThaneWhiterun, ThaneEastmarch, ThaneRift, ThanePale, ThaneFalkreath,
                                      ThaneHjaalmarch, ThaneWinterhold, ArchMage, Harbinger, GuildMaster, Listener, Foal, Reclamator, kCount };
    // Foal and Reclamator (DHR-20, sibling deeds): a foal of the player's born in DovahStable, which opens the horse in
    // every posture but rearing; the first Reclamator built in DovahWorks, which opens the cogwheel.
    std::string_view Name(Grant);
    Grant                ThaneOf(Hold a_hold);    // the grant for being made Thane of this hold
    std::optional<Hold>  HoldOf(Grant a_grant);   // the hold a Thane grant is for, or nullopt

    struct Earned
    {
        // version 2 (DHR-20, augmentations): the grants, then the offers answered; version 1 had the grants only
        static constexpr std::uint32_t kFormatVersion = 2;
        std::uint32_t                  bits = 0;
        std::uint32_t                  answered = 0;  // offers the player said yes or no to, each once

        bool Has(Grant a_grant) const { return (bits >> static_cast<int>(a_grant)) & 1u; }
        void Add(Grant a_grant) { bits |= 1u << static_cast<int>(a_grant); }
        bool Answered(Grant a_grant) const { return (answered >> static_cast<int>(a_grant)) & 1u; }
        void Answer(Grant a_grant) { answered |= 1u << static_cast<int>(a_grant); }
        bool operator==(const Earned&) const = default;

        std::vector<std::uint8_t> Write() const;
        // false (and nothing earned) for a record it can't read; grants it doesn't know are dropped
        bool Read(std::span<const std::uint8_t> a_bytes, std::uint32_t a_version);
    };

    // the grant a charge waits for, or nullopt when it is open from the start
    std::optional<Grant> GrantFor(Charge a_charge);
    // Where the game keeps who is a hold's Thane. A jarl names the player Thane through FavorJarlsMakeFriendsScript's
    // GetOutofJailCard (on Skyrim.esm's FavorJarlsMakeFriends, 0x87E24; the jarls' Favor250 to Favor258 quests at stage
    // 25 and FreeformRiftenThane at 200 call it), which sets the hold's variable for the jarl's side, the Empire's or
    // the Stormcloaks', to 1. The guards' "you're a Thane here" dialogue reads the same variables. Riften's is spelt
    // "GetoutofJail" in the game's script.
    inline constexpr std::uint32_t kThaneQuest = 0x87E24;  // FavorJarlsMakeFriends
    inline constexpr std::string_view kThaneScript = "FavorJarlsMakeFriendsScript";
    struct ThaneRecord
    {
        Hold             hold;
        std::string_view imperial, sons;  // the script's variables, as compiled
    };
    std::span<const ThaneRecord> ThaneRecords();  // one per hold, in the order of Hold

    // DHR-20, guild offices: where the game keeps who heads a guild, from Skyrim.esm.
    //   Arch-Mage: MG08 ("The Eye of Magnus", 0x1F258) stage 200 adds the player to CollegeofWinterholdArchMageFaction.
    //   Harbinger: C06 ("Glory of the Dead", 0x1CEF6) stage 200 adds the player to CompanionsHarbingerFaction.
    //   Guild Master: TGLeadership ("Under New Management", 0xD7D69) is completed at stage 200, with the Guild Master
    //   achievement.
    //   Listener: DB04 ("Whispers in the Dark", 0x1EA53), where the Night Mother speaks to the player, is completed at
    //   stage 200.
    struct OfficeRecord
    {
        Grant         grant;
        std::uint32_t faction;  // the player is in this faction, or 0
        std::uint32_t quest;    // this quest is completed, or 0
    };
    std::span<const OfficeRecord> OfficeRecords();  // one per office, in the order of Grant
    bool                          IsOffice(Grant a_grant);

    // DHR-20, augmentations: the grants whose canton the Herald tab offers once earned, never putting it on by itself:
    // the dragon (its canton of honour) and each hold (its Thane's canton)
    bool OffersCanton(Grant a_grant);
    // the next canton to offer: earned, not answered yet, and not already borne by these arms; nullopt when none
    std::optional<Grant> NextOffer(const Earned& a_earned, const Arms& a_arms);
    // these arms with the grant's canton in the canton's place (a canton, Thane's canton or canton of honour before it
    // gives way)
    Arms WithCanton(Arms a_arms, Grant a_grant);

    // the grant a Thane's canton waits for
    inline Grant GrantFor(Hold a_hold) { return ThaneOf(a_hold); }
    // the grants these arms need that aren't earned yet (their charges, a crest, and a Thane's canton), each once, in the
    // table's order
    std::vector<Grant> Missing(const Arms& a_arms, const Earned& a_earned);
    // the charges still waiting, for a roll to leave out
    std::vector<Charge> Barred(const Earned& a_earned);
}
