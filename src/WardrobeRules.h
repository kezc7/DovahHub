#pragma once
// DHUB-116 to DHUB-120: the Wardrobe's rules, with no game types, so the native tests can drive every case.
// Wardrobe.inc reads the game (where someone is, what they wear, who they are to the player) and asks these.
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace DovahHub::WardrobeRules
{
    // ---- DHUB-116: situations ----
    // The saved slots, in the order wardrobe.json has always used, then the two new ones. Combat isn't a slot: in a
    // fight they wear their usual outfit.
    inline constexpr int kAdventuring = 0;
    inline constexpr int kTown = 1;
    inline constexpr int kHome = 2;
    inline constexpr int kSleep = 3;
    inline constexpr int kCastle = 4;
    inline constexpr int kCold = 5;
    inline constexpr int kSlots = 6;
    inline constexpr int kCombat = 6;
    inline constexpr std::array<const char*, 7> kNames{ "adventuring", "town", "home", "sleep", "castle", "cold", "combat" };
    using Slots = std::array<int, kSlots>;

    // What the game says about where someone is.
    struct Place
    {
        bool sleeping = false;       // actually asleep (not about to be)
        bool home = false;           // a player house, or inside one
        bool castle = false;         // a jarl's palace or keep, or inside one
        bool town = false;           // a city, town, settlement, dwelling or inn, or inside one
        bool outdoors = false;       // an exterior cell
        bool precipitation = false;  // rain or snow falling now
        bool snowyRegion = false;    // the region's weather is mostly snow
    };

    // Sleep > Castle > Home > Town > Cold > Adventuring.
    inline int SituationOf(const Place& a_place)
    {
        if (a_place.sleeping) return kSleep;
        if (a_place.castle) return kCastle;
        if (a_place.home) return kHome;
        if (a_place.town) return kTown;
        if (a_place.outdoors && (a_place.precipitation || a_place.snowyRegion)) return kCold;
        return kAdventuring;
    }

    // The location chain, at most 8 deep (a bedroom inside a player house, a palace inside a city; a broken chain
    // that loops ends there). Any game location type with HasKeyword and parentLoc.
    template <class Location, class Keyword>
    void ReadLocation(Location* a_location, Keyword* a_house, Keyword* a_castle, const std::vector<Keyword*>& a_townish, Place& a_out)
    {
        for (int depth = 0; a_location && depth < 8; ++depth, a_location = a_location->parentLoc) {
            if (a_house && a_location->HasKeyword(a_house)) a_out.home = true;
            if (a_castle && a_location->HasKeyword(a_castle)) a_out.castle = true;
            for (auto* keyword : a_townish) {
                if (keyword && a_location->HasKeyword(keyword)) a_out.town = true;
            }
        }
    }

    // A region counts as snowy when snow weathers make up at least half of its weather chances.
    inline bool SnowyRegion(int a_snowChance, int a_allChance) { return a_allChance > 0 && a_snowChance * 2 >= a_allChance; }

    // One person's plan. usual: the Everyday outfit (0 = their own). slots: per situation, 0 = falls back, -1 = their
    // own outfit, else an outfit id. random: with Random on for a situation, the outfits it picks from.
    struct Plan
    {
        int usual = 0;
        Slots slots{};
        std::array<std::vector<int>, kSlots> random{};
    };

    // Where an empty situation falls back to: Castle to Town, the rest to Everyday (-1).
    inline int FallbackOf(int a_situation) { return a_situation == kCastle ? kTown : -1; }

    // The outfit to wear: in a fight their usual; else the situation's own (Random: what was rolled for it), else its
    // fallback's, else Everyday (Random on Everyday: what was rolled for it), else their usual. 0 = their own outfit.
    // A slot's fixed choice of an outfit since deleted falls through, as before.
    // a_exists(id): the outfit is in the library. a_rolled(slot): the outfit rolled for that slot this time, or 0.
    template <class Exists, class Rolled>
    int Resolve(const Plan& a_plan, int a_situation, bool a_inCombat, Exists a_exists, Rolled a_rolled)
    {
        const int usual = a_plan.usual > 0 && a_exists(a_plan.usual) ? a_plan.usual : 0;
        if (a_inCombat) return usual;
        const auto fromSlot = [&](int a_slot, int& a_out) {
            if (!a_plan.random[a_slot].empty()) {
                const int rolled = a_rolled(a_slot);
                const auto& pool = a_plan.random[a_slot];
                if (rolled > 0 && a_exists(rolled) && std::find(pool.begin(), pool.end(), rolled) != pool.end()) {
                    a_out = rolled;
                    return true;
                }
            }
            const int slot = a_plan.slots[a_slot];
            if (slot < 0) {
                a_out = 0;
                return true;
            }
            if (slot > 0 && a_exists(slot)) {
                a_out = slot;
                return true;
            }
            return false;
        };
        int out = 0;
        if (a_situation < 0 || a_situation >= kSlots) return usual;
        for (int slot = a_situation; slot > kAdventuring && slot < kSlots; slot = FallbackOf(slot)) {
            if (fromSlot(slot, out)) return out;
        }
        // Everyday: Random on it first; then, only while adventuring (as before), the old adventuring slot.
        if (!a_plan.random[kAdventuring].empty()) {
            const int rolled = a_rolled(kAdventuring);
            const auto& pool = a_plan.random[kAdventuring];
            if (rolled > 0 && a_exists(rolled) && std::find(pool.begin(), pool.end(), rolled) != pool.end()) return rolled;
        }
        if (a_situation == kAdventuring) {
            const int slot = a_plan.slots[kAdventuring];
            if (slot < 0) return 0;
            if (slot > 0 && a_exists(slot)) return slot;
        }
        return usual;
    }

    // Which slot a situation's Random pick is kept under: its own when it has Random on, else its fallback's, else
    // Everyday's. -1: no Random decides it.
    inline int RollSlot(const Plan& a_plan, int a_situation)
    {
        if (a_situation < 0 || a_situation >= kSlots) return -1;
        for (int slot = a_situation; slot > kAdventuring && slot < kSlots; slot = FallbackOf(slot)) {
            if (!a_plan.random[slot].empty()) return slot;
            if (a_plan.slots[slot] != 0) return -1;  // a fixed choice decides first
        }
        return a_plan.random[kAdventuring].empty() ? -1 : kAdventuring;
    }

    // A pick from the pool (outfits that still exist), not the one worn now when there's another. a_random: any number.
    inline int Roll(const std::vector<int>& a_pool, int a_current, std::uint32_t a_random)
    {
        std::vector<int> choices;
        for (const int id : a_pool) {
            if (id > 0 && id != a_current && std::find(choices.begin(), choices.end(), id) == choices.end()) choices.push_back(id);
        }
        if (choices.empty()) return std::find(a_pool.begin(), a_pool.end(), a_current) != a_pool.end() ? a_current : 0;
        return choices[a_random % choices.size()];
    }

    // ---- DHUB-117: what dressed NPCs may wear in slots their outfit leaves empty ----
    enum class EmptySlots : int { Everything = 0, NoHeadgear = 1, OutfitOnly = 2 };
    inline constexpr EmptySlots kDefaultEmptySlots = EmptySlots::NoHeadgear;
    // Biped slots 30 head, 31 hair, 41 long hair, 42 circlet and 43 ears: helmets, hoods, hats and circlets.
    inline constexpr std::uint32_t kHeadgearSlots = (1u << 0) | (1u << 1) | (1u << 11) | (1u << 12) | (1u << 13);
    // Slot 39, the shield: a fighting tool, never taken off by this rule.
    inline constexpr std::uint32_t kShieldSlot = 1u << 9;

    inline const char* EmptySlotsName(EmptySlots a_rule)
    {
        return a_rule == EmptySlots::Everything ? "everything" : a_rule == EmptySlots::OutfitOnly ? "outfit" : "noHeadgear";
    }

    inline EmptySlots EmptySlotsFrom(std::string_view a_name)
    {
        return a_name == "everything" ? EmptySlots::Everything : a_name == "outfit" ? EmptySlots::OutfitOnly : kDefaultEmptySlots;
    }

    // May this worn piece, not one of the outfit's, stay on? A piece in a slot the outfit covers is the outfit's to
    // decide (and a better copy or a moved piece of the player's sits there on purpose), so it stays.
    inline bool KeepExtra(EmptySlots a_rule, std::uint32_t a_pieceSlots, std::uint32_t a_outfitSlots)
    {
        if (a_pieceSlots == 0 || (a_pieceSlots & a_outfitSlots) != 0 || (a_pieceSlots & kShieldSlot) != 0) return true;
        switch (a_rule) {
        case EmptySlots::Everything: return true;
        case EmptySlots::OutfitOnly: return false;
        default: return (a_pieceSlots & kHeadgearSlots) == 0;
        }
    }

    // ---- DHUB-118: a better copy of a worn piece ----
    struct Copy
    {
        bool enchanted = false;
        float health = 1.0f;  // tempering: 1.0 untempered, 1.1 fine, ... (the game's ExtraHealth)
    };

    // The same armour record, enchanted where the worn one isn't, or as enchanted and tempered higher. An enchanted
    // piece is never swapped for a plain one, however well tempered.
    inline bool IsBetterCopy(const Copy& a_worn, const Copy& a_candidate)
    {
        if (a_candidate.enchanted != a_worn.enchanted) return a_candidate.enchanted;
        return a_candidate.health > a_worn.health + 0.001f;
    }

    // ---- DHUB-119: who can be dressed ----
    enum class Access : int { Full = 0, SaveOnly = 1, Off = 2 };
    enum class Group : int { FollowersAndSpouse = 0, Friends = 1, Others = 2 };

    inline const char* AccessName(Access a_access)
    {
        return a_access == Access::Full ? "full" : a_access == Access::SaveOnly ? "save" : "off";
    }

    inline Access AccessFrom(std::string_view a_name, Access a_default)
    {
        return a_name == "full" ? Access::Full : a_name == "save" ? Access::SaveOnly : a_name == "off" ? Access::Off : a_default;
    }

    struct Who
    {
        Access followers = Access::Full;
        Access friends = Access::SaveOnly;
        Access others = Access::Off;
    };

    struct Person
    {
        bool child = false;
        bool unique = true;
        bool follower = false;
        bool spouse = false;
        int rank = 0;  // the game's relationship rank with the player: 1 friend .. 4 lover, below 0 a foe
    };

    inline Group GroupOf(const Person& a_person)
    {
        if (a_person.follower || a_person.spouse) return Group::FollowersAndSpouse;
        return a_person.rank >= 1 ? Group::Friends : Group::Others;
    }

    // What the Wardrobe may do with them, and why not more (English, for the page; empty when Full).
    struct Verdict
    {
        Access access = Access::Full;
        Group group = Group::Others;
        std::string why;
    };

    inline Verdict AccessFor(const Who& a_who, const Person& a_person)
    {
        Verdict out;
        out.group = GroupOf(a_person);
        if (a_person.child) {
            out.access = Access::Off;
            out.why = "Children can't be dressed.";
            return out;
        }
        out.access = out.group == Group::FollowersAndSpouse ? a_who.followers : out.group == Group::Friends ? a_who.friends : a_who.others;
        if (out.access == Access::Off) {
            out.why = out.group == Group::FollowersAndSpouse ? "Dressing followers and your spouse is off in the Wardrobe settings."
                      : out.group == Group::Friends          ? "Dressing friends is off in the Wardrobe settings."
                                                             : "Dressing people who aren't your friends is off in the Wardrobe settings.";
            return out;
        }
        if (!a_person.unique) {
            out.access = Access::SaveOnly;
            out.why = "Only unique characters can be dressed: their outfit is shared with every copy.";
            return out;
        }
        if (out.access == Access::SaveOnly) {
            out.why = out.group == Group::FollowersAndSpouse ? "Followers and your spouse are Save only in the Wardrobe settings: save what they wear, but not change it."
                      : out.group == Group::Friends          ? "Friends are Save only in the Wardrobe settings: save what they wear, but not change it."
                                                             : "Everyone else is Save only in the Wardrobe settings: save what they wear, but not change it.";
        }
        return out;
    }

    // ---- DHUB-120: the player's own pieces, moved to someone ----
    // One piece, told apart from other copies of its record by what was done to it.
    struct Moved
    {
        std::string key;      // the armour record, "plugin|local"
        std::string enchant;  // its enchantment's key, "" for none
        int temper = 0;       // ExtraHealth x 1000, 0 untempered (1000 and 0 are the same)
        std::string name;     // what it was called, for the page and the log

        bool Same(const Moved& a_other) const
        {
            const auto norm = [](int a_t) { return a_t == 1000 ? 0 : a_t; };
            return key == a_other.key && enchant == a_other.enchant && norm(temper) == norm(a_other.temper);
        }
    };

    // A dressing with moved pieces: the outfit's records it makes copies of, the moved pieces it puts on instead, and
    // the moved pieces that are gone (taken back, dropped, sold) and so leave the books.
    struct MovedPlan
    {
        std::vector<std::string> make;
        std::vector<Moved> wear;
        std::vector<Moved> gone;
    };

    // a_has(piece): they still carry it. A record is made only when no moved piece of it is still with them.
    template <class Has>
    MovedPlan PlanMoved(const std::vector<std::string>& a_outfit, const std::vector<Moved>& a_moved, Has a_has)
    {
        MovedPlan out;
        std::vector<bool> used(a_moved.size(), false);
        for (std::size_t i = 0; i < a_moved.size(); ++i) {
            if (!a_has(a_moved[i])) {
                out.gone.push_back(a_moved[i]);
                used[i] = true;
            }
        }
        for (const auto& key : a_outfit) {
            bool covered = false;
            for (std::size_t i = 0; i < a_moved.size() && !covered; ++i) {
                if (!used[i] && a_moved[i].key == key) {
                    used[i] = true;
                    covered = true;
                    out.wear.push_back(a_moved[i]);
                }
            }
            if (!covered) out.make.push_back(key);
        }
        return out;
    }

    // The books after a move or a give-back. Adding a piece already there does nothing; removing takes one match.
    inline bool AddMoved(std::vector<Moved>& a_books, const Moved& a_piece)
    {
        for (const auto& piece : a_books) {
            if (piece.Same(a_piece)) return false;
        }
        a_books.push_back(a_piece);
        return true;
    }

    inline bool RemoveMoved(std::vector<Moved>& a_books, const Moved& a_piece)
    {
        for (auto it = a_books.begin(); it != a_books.end(); ++it) {
            if (it->Same(a_piece)) {
                a_books.erase(it);
                return true;
            }
        }
        return false;
    }

    // DHUB-209: a move or a give-back landed when the one receiving it holds one more of the record than before.
    // RemoveItem to another container can fail without a word (a full or refused container, an item scripts hold
    // back), so the books record only what arrived.
    inline bool Landed(std::int32_t a_before, std::int32_t a_after) { return a_after > a_before; }

    // DHUB-209: a moved piece booked only once it reached them.
    inline bool BookIfLanded(std::vector<Moved>& a_books, const Moved& a_piece, bool a_landed)
    {
        return a_landed && AddMoved(a_books, a_piece);
    }

    // DHUB-209: Restore's give-back, piece by piece. a_give(piece) tries to hand it back and says how it went. A piece
    // that came back, or that they no longer have (taken back, sold: as the dress pass drops it), leaves the books;
    // one whose return didn't land stays on them, so a later Restore can try again.
    enum class GiveBack { Returned, Gone, Failed };
    template <class Give>
    void GiveBackMoved(std::vector<Moved>& a_books, Give a_give)
    {
        std::vector<Moved> kept;
        for (const auto& piece : a_books) {
            if (a_give(piece) == GiveBack::Failed) kept.push_back(piece);
        }
        a_books = std::move(kept);
    }

    // May this piece of the player's be offered for moving? Never a quest item; never a favourite while that guard
    // is on; never one the player is wearing (take it off first).
    inline bool CanOffer(bool a_quest, bool a_favourite, bool a_worn, bool a_keepFavourites)
    {
        return !a_quest && !(a_favourite && a_keepFavourites) && !a_worn;
    }
}
