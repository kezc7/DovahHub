// DHUB-116 to DHUB-120: the Wardrobe's rules (src/WardrobeRules.h), every case.
#include <cstdlib>
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

#include <map>
#include <set>

#include "WardrobeRules.h"

using namespace DovahHub::WardrobeRules;

namespace
{
    struct Keyword { int id; };
    struct Location
    {
        std::vector<int> tags;
        Location* parentLoc = nullptr;
        bool HasKeyword(Keyword* a_k) const { for (int id : tags) if (id == a_k->id) return true; return false; }
    };

    Place At(Location* a_location)
    {
        static Keyword house{ 1 }, castle{ 2 }, city{ 3 }, inn{ 4 };
        static std::vector<Keyword*> townish{ &city, &inn };
        Place place;
        ReadLocation(a_location, &house, &castle, townish, place);
        return place;
    }
}

int main()
{
    // ---- DHUB-116: the situation, Sleep > Castle > Home > Town > Cold > Adventuring, every combination ----
    for (int bits = 0; bits < 128; ++bits) {
        Place p;
        p.sleeping = bits & 1; p.castle = bits & 2; p.home = bits & 4; p.town = bits & 8;
        p.outdoors = bits & 16; p.precipitation = bits & 32; p.snowyRegion = bits & 64;
        const int expect = p.sleeping ? kSleep : p.castle ? kCastle : p.home ? kHome : p.town ? kTown
                         : p.outdoors && (p.precipitation || p.snowyRegion) ? kCold : kAdventuring;
        CHECK(SituationOf(p) == expect);
    }
    // Cold needs the outdoors: snow on the roof of an inn's cellar isn't cold.
    CHECK(SituationOf(Place{ false, false, false, false, false, true, true }) == kAdventuring);
    CHECK(SituationOf(Place{ false, false, false, false, true, true, false }) == kCold);
    CHECK(SituationOf(Place{ false, false, false, false, true, false, true }) == kCold);
    CHECK(SituationOf(Place{ false, false, false, true, true, true, true }) == kTown);  // rain in town is town

    // The location chain: a palace inside a city is a castle; a bedroom in a house is home; a loop ends.
    Location whiterun{ { 3 } }, palace{ { 2 }, &whiterun }, house{ { 1 }, &whiterun }, bedroom{ {}, &house }, wilds{ {} }, loop{ {} };
    loop.parentLoc = &loop;
    CHECK(SituationOf(At(&palace)) == kCastle && At(&palace).town);
    CHECK(SituationOf(At(&bedroom)) == kHome);
    CHECK(SituationOf(At(&whiterun)) == kTown);
    CHECK(SituationOf(At(&wilds)) == kAdventuring);
    CHECK(SituationOf(At(&loop)) == kAdventuring);
    CHECK(SituationOf(At(nullptr)) == kAdventuring);
    std::vector<Location> chain(9);
    for (std::size_t i = 0; i + 1 < chain.size(); ++i) chain[i].parentLoc = &chain[i + 1];
    chain.back().tags = { 3 };  // the 9th up is a city: past the 8 the chain reads
    CHECK(!At(&chain.front()).town);
    CHECK(At(&chain[1]).town);

    CHECK(SnowyRegion(60, 100) && SnowyRegion(50, 100) && !SnowyRegion(49, 100) && !SnowyRegion(0, 0));
    CHECK(std::string(kNames[kCastle]) == "castle" && std::string(kNames[kCold]) == "cold" && std::string(kNames[kCombat]) == "combat");

    // ---- Resolve: their usual in a fight; the situation's own; Castle falls back to Town; the rest to Everyday ----
    const std::set<int> library{ 1, 2, 3, 4, 5, 6, 7 };
    const auto exists = [&](int a_id) { return library.contains(a_id); };
    std::map<int, int> rolls;
    const auto rolled = [&](int a_slot) { const auto it = rolls.find(a_slot); return it == rolls.end() ? 0 : it->second; };
    Plan lydia;
    lydia.usual = 1;
    CHECK(Resolve(lydia, kAdventuring, false, exists, rolled) == 1);
    for (int s = 0; s < kSlots; ++s) CHECK(Resolve(lydia, s, false, exists, rolled) == 1);  // nothing set: the usual
    lydia.slots[kTown] = 2;
    lydia.slots[kHome] = -1;
    lydia.slots[kSleep] = 3;
    lydia.slots[kCold] = 4;
    CHECK(Resolve(lydia, kTown, false, exists, rolled) == 2);
    CHECK(Resolve(lydia, kCastle, false, exists, rolled) == 2);  // Castle with no outfit: Town's
    CHECK(Resolve(lydia, kHome, false, exists, rolled) == 0);    // their own, on purpose
    CHECK(Resolve(lydia, kSleep, false, exists, rolled) == 3);
    CHECK(Resolve(lydia, kCold, false, exists, rolled) == 4);
    lydia.slots[kCastle] = 5;
    CHECK(Resolve(lydia, kCastle, false, exists, rolled) == 5);
    lydia.slots[kCastle] = -1;
    CHECK(Resolve(lydia, kCastle, false, exists, rolled) == 0);  // own outfit in a castle, not Town's
    for (int s = 0; s < kSlots; ++s) CHECK(Resolve(lydia, s, true, exists, rolled) == 1);  // every fight: the usual
    lydia.usual = 0;
    CHECK(Resolve(lydia, kTown, true, exists, rolled) == 0);  // no usual: their own in a fight
    lydia.usual = 99;
    CHECK(Resolve(lydia, kAdventuring, false, exists, rolled) == 0 && Resolve(lydia, kAdventuring, true, exists, rolled) == 0);
    lydia.usual = 1;
    lydia.slots[kTown] = 99;  // deleted since: falls through to Everyday
    lydia.slots[kCastle] = 0;
    CHECK(Resolve(lydia, kTown, false, exists, rolled) == 1 && Resolve(lydia, kCastle, false, exists, rolled) == 1);
    // The old adventuring slot counts only while adventuring, as before.
    lydia.slots[kAdventuring] = 6;
    CHECK(Resolve(lydia, kAdventuring, false, exists, rolled) == 6 && Resolve(lydia, kTown, false, exists, rolled) == 1);
    lydia.slots[kAdventuring] = -1;
    CHECK(Resolve(lydia, kAdventuring, false, exists, rolled) == 0);
    lydia.slots[kAdventuring] = 0;
    CHECK(Resolve(lydia, -1, false, exists, rolled) == 1 && Resolve(lydia, kSlots, false, exists, rolled) == 1);

    // Random: what was rolled for the slot, if it's still in the pool and the library; else the fixed choice.
    Plan zora;
    zora.usual = 1;
    zora.random[kTown] = { 2, 3 };
    CHECK(RollSlot(zora, kTown) == kTown && RollSlot(zora, kCastle) == kTown && RollSlot(zora, kHome) == -1);
    CHECK(Resolve(zora, kTown, false, exists, rolled) == 1);  // nothing rolled yet, no fixed choice: Everyday
    rolls[kTown] = 3;
    CHECK(Resolve(zora, kTown, false, exists, rolled) == 3 && Resolve(zora, kCastle, false, exists, rolled) == 3);
    CHECK(Resolve(zora, kTown, true, exists, rolled) == 1);  // a fight still means the usual
    rolls[kTown] = 7;  // not in the pool
    CHECK(Resolve(zora, kTown, false, exists, rolled) == 1);
    zora.slots[kTown] = 4;
    CHECK(Resolve(zora, kTown, false, exists, rolled) == 4);
    zora.slots[kCastle] = 5;
    CHECK(RollSlot(zora, kCastle) == -1);  // Castle's fixed choice decides first
    zora.random[kAdventuring] = { 6, 7 };
    rolls[kAdventuring] = 7;
    CHECK(RollSlot(zora, kHome) == kAdventuring && RollSlot(zora, kAdventuring) == kAdventuring && RollSlot(zora, kCold) == kAdventuring);
    CHECK(Resolve(zora, kHome, false, exists, rolled) == 7 && Resolve(zora, kAdventuring, false, exists, rolled) == 7);
    CHECK(Resolve(zora, kHome, true, exists, rolled) == 1);
    CHECK(RollSlot(zora, -1) == -1 && RollSlot(zora, kSlots) == -1);

    // Roll: never the one worn now when there's another; duplicates and empty ids count once; a pool of one.
    for (std::uint32_t r = 0; r < 50; ++r) {
        const int pick = Roll({ 2, 3, 4 }, 3, r);
        CHECK(pick == 2 || pick == 4);
    }
    CHECK(Roll({ 2, 2, 0, 3 }, 2, 0) == 3 && Roll({ 2, 2, 0, 3 }, 2, 7) == 3);
    CHECK(Roll({ 5 }, 5, 3) == 5 && Roll({ 5 }, 0, 3) == 5 && Roll({}, 0, 1) == 0 && Roll({ 0 }, 0, 1) == 0);
    std::set<int> seen;
    for (std::uint32_t r = 0; r < 12; ++r) seen.insert(Roll({ 2, 3, 4 }, 0, r));
    CHECK(seen == (std::set<int>{ 2, 3, 4 }));

    // ---- DHUB-117: what may stay on in slots the outfit leaves empty ----
    const std::uint32_t body = 1u << 2, hands = 1u << 3, feet = 1u << 7, helmet = (1u << 0) | (1u << 1), hood = 1u << 1, circlet = 1u << 12,
                        ring = 1u << 6, amulet = 1u << 5, shield = 1u << 9, ears = 1u << 13;
    const std::uint32_t outfit = body | hands | feet;
    static_assert(kDefaultEmptySlots == EmptySlots::NoHeadgear);
    for (const std::uint32_t head : { helmet, hood, circlet, ears, 1u << 11 }) {
        CHECK(KeepExtra(EmptySlots::Everything, head, outfit));
        CHECK(!KeepExtra(EmptySlots::NoHeadgear, head, outfit));
        CHECK(!KeepExtra(EmptySlots::OutfitOnly, head, outfit));
    }
    for (const std::uint32_t other : { ring, amulet }) {
        CHECK(KeepExtra(EmptySlots::Everything, other, outfit) && KeepExtra(EmptySlots::NoHeadgear, other, outfit) &&
              !KeepExtra(EmptySlots::OutfitOnly, other, outfit));
    }
    for (const auto rule : { EmptySlots::Everything, EmptySlots::NoHeadgear, EmptySlots::OutfitOnly }) {
        CHECK(KeepExtra(rule, shield, outfit));          // never the shield
        CHECK(KeepExtra(rule, body, outfit));            // a piece in the outfit's own slot: the outfit decides
        CHECK(KeepExtra(rule, helmet, outfit | helmet));  // an outfit with a helmet: their helmet slot isn't empty
        CHECK(KeepExtra(rule, 0, outfit));
    }
    CHECK(KeepExtra(EmptySlots::NoHeadgear, helmet | amulet, body) == false);  // a piece touching the head counts as headgear
    CHECK(EmptySlotsFrom("everything") == EmptySlots::Everything && EmptySlotsFrom("outfit") == EmptySlots::OutfitOnly &&
          EmptySlotsFrom("noHeadgear") == EmptySlots::NoHeadgear && EmptySlotsFrom("junk") == EmptySlots::NoHeadgear);
    for (const auto rule : { EmptySlots::Everything, EmptySlots::NoHeadgear, EmptySlots::OutfitOnly }) CHECK(EmptySlotsFrom(EmptySlotsName(rule)) == rule);

    // ---- DHUB-118: is this a better copy? ----
    CHECK(IsBetterCopy({ false, 1.0f }, { true, 1.0f }));    // enchanted
    CHECK(IsBetterCopy({ false, 1.0f }, { true, 0.9f }));    // enchanted beats tempering
    CHECK(!IsBetterCopy({ true, 1.0f }, { false, 1.6f }));   // never trade an enchantment for tempering
    CHECK(IsBetterCopy({ false, 1.0f }, { false, 1.1f }));   // tempered higher
    CHECK(IsBetterCopy({ true, 1.2f }, { true, 1.3f }));
    CHECK(!IsBetterCopy({ false, 1.2f }, { false, 1.2f }));  // the same is not better
    CHECK(!IsBetterCopy({ false, 1.2f }, { false, 1.2005f }));
    CHECK(!IsBetterCopy({ false, 1.3f }, { false, 1.1f }));
    CHECK(!IsBetterCopy({ true, 1.0f }, { true, 1.0f }));

    // ---- DHUB-119: who can be dressed ----
    const Who defaults;
    CHECK(defaults.followers == Access::Full && defaults.friends == Access::SaveOnly && defaults.others == Access::Off);
    const Person follower{ false, true, true, false, 0 }, spouse{ false, true, false, true, 4 }, friendly{ false, true, false, false, 1 },
        lover{ false, true, false, false, 4 }, stranger{ false, true, false, false, 0 }, foe{ false, true, false, false, -2 },
        child{ true, true, true, false, 1 }, guard{ false, false, false, false, 0 };
    CHECK(GroupOf(follower) == Group::FollowersAndSpouse && GroupOf(spouse) == Group::FollowersAndSpouse);
    CHECK(GroupOf(friendly) == Group::Friends && GroupOf(lover) == Group::Friends);
    CHECK(GroupOf(stranger) == Group::Others && GroupOf(foe) == Group::Others);
    CHECK(AccessFor(defaults, follower).access == Access::Full && AccessFor(defaults, follower).why.empty());
    CHECK(AccessFor(defaults, spouse).access == Access::Full);
    CHECK(AccessFor(defaults, friendly).access == Access::SaveOnly && AccessFor(defaults, friendly).why.starts_with("Friends are Save only"));
    CHECK(AccessFor(defaults, stranger).access == Access::Off && AccessFor(defaults, stranger).why.starts_with("Dressing people who aren't"));
    CHECK(AccessFor(defaults, child).access == Access::Off && AccessFor(defaults, child).why == "Children can't be dressed.");
    Who open{ Access::Full, Access::Full, Access::Full };
    CHECK(AccessFor(open, child).access == Access::Off);  // never children
    CHECK(AccessFor(open, stranger).access == Access::Full && AccessFor(open, foe).access == Access::Full);
    CHECK(AccessFor(open, guard).access == Access::SaveOnly && AccessFor(open, guard).why.starts_with("Only unique characters"));
    Who closed{ Access::Off, Access::Off, Access::SaveOnly };
    CHECK(AccessFor(closed, follower).access == Access::Off && AccessFor(closed, follower).why.starts_with("Dressing followers"));
    CHECK(AccessFor(closed, friendly).access == Access::Off && AccessFor(closed, friendly).why.starts_with("Dressing friends"));
    CHECK(AccessFor(closed, stranger).access == Access::SaveOnly && AccessFor(closed, stranger).why.starts_with("Everyone else is Save only"));
    CHECK(AccessFor(closed, guard).access == Access::SaveOnly);
    CHECK(AccessFor(Who{ Access::SaveOnly, Access::Full, Access::Off }, spouse).why.starts_with("Followers and your spouse are Save only"));
    for (const auto access : { Access::Full, Access::SaveOnly, Access::Off }) CHECK(AccessFrom(AccessName(access), Access::Full) == access);
    CHECK(AccessFrom("junk", Access::SaveOnly) == Access::SaveOnly);

    // ---- DHUB-120: the books for the player's own pieces ----
    const Moved cuirass{ "Skyrim.esm|0x12E49", "", 1100, "Iron Armor" }, boots{ "Skyrim.esm|0x12E4B", "Skyrim.esm|0x10EB7", 0, "Iron Boots of Resist Frost" },
                boots2{ "Skyrim.esm|0x12E4B", "", 0, "Iron Boots" };
    CHECK(cuirass.Same(Moved{ "Skyrim.esm|0x12E49", "", 1100, "renamed" }));
    CHECK(!cuirass.Same(Moved{ "Skyrim.esm|0x12E49", "", 1200, "" }) && !boots.Same(boots2));
    CHECK(boots2.Same(Moved{ "Skyrim.esm|0x12E4B", "", 1000, "" }));  // 1.000 and untempered are the same
    std::vector<Moved> books;
    CHECK(AddMoved(books, cuirass) && AddMoved(books, boots) && !AddMoved(books, cuirass) && books.size() == 2);
    const std::vector<std::string> outfitKeys{ "Skyrim.esm|0x12E49", "Skyrim.esm|0x12E4B", "Skyrim.esm|0x12E46" };
    auto plan = PlanMoved(outfitKeys, books, [](const Moved&) { return true; });
    CHECK(plan.make == std::vector<std::string>{ "Skyrim.esm|0x12E46" } && plan.wear.size() == 2 && plan.gone.empty());
    // After a load the same books give the same plan: nothing made twice, nothing lost.
    auto again = PlanMoved(outfitKeys, books, [](const Moved&) { return true; });
    CHECK(again.make == plan.make && again.wear.size() == 2);
    // Taken back: the record is made again, and the piece leaves the books.
    plan = PlanMoved(outfitKeys, books, [&](const Moved& a_piece) { return !a_piece.Same(boots); });
    CHECK(plan.gone.size() == 1 && plan.gone[0].Same(boots) && plan.wear.size() == 1 && plan.wear[0].Same(cuirass));
    CHECK((plan.make == std::vector<std::string>{ "Skyrim.esm|0x12E4B", "Skyrim.esm|0x12E46" }));
    // A moved piece another outfit doesn't use stays with them, unworn, and on the books.
    plan = PlanMoved({ "Skyrim.esm|0x12E46" }, books, [](const Moved&) { return true; });
    CHECK(plan.make.size() == 1 && plan.wear.empty() && plan.gone.empty());
    // Two moved copies of one record: one is worn per record.
    std::vector<Moved> two{ boots, boots2 };
    plan = PlanMoved({ "Skyrim.esm|0x12E4B" }, two, [](const Moved&) { return true; });
    CHECK(plan.wear.size() == 1 && plan.wear[0].Same(boots) && plan.make.empty());
    CHECK(RemoveMoved(books, boots) && !RemoveMoved(books, boots) && books.size() == 1);
    CHECK(RemoveMoved(books, Moved{ "Skyrim.esm|0x12E49", "", 1100, "" }) && books.empty());
    // DHUB-209: a move is booked only once it landed; Restore keeps the entries whose return didn't land.
    CHECK(Landed(0, 1) && Landed(2, 3) && !Landed(1, 1) && !Landed(2, 1));
    std::vector<Moved> ledger;
    CHECK(!BookIfLanded(ledger, cuirass, Landed(1, 1)) && ledger.empty());  // the move failed: no entry
    CHECK(BookIfLanded(ledger, cuirass, Landed(1, 2)) && ledger.size() == 1);
    CHECK(!BookIfLanded(ledger, cuirass, true) && ledger.size() == 1);      // already booked
    CHECK(BookIfLanded(ledger, boots, true) && BookIfLanded(ledger, boots2, true) && ledger.size() == 3);
    int tries = 0;
    GiveBackMoved(ledger, [&](const Moved& a_piece) {
        ++tries;
        if (a_piece.Same(cuirass)) return GiveBack::Returned;
        if (a_piece.Same(boots)) return GiveBack::Failed;  // the return didn't land
        return GiveBack::Gone;                              // they no longer have it
    });
    CHECK(tries == 3 && ledger.size() == 1 && ledger[0].Same(boots));
    GiveBackMoved(ledger, [](const Moved&) { return GiveBack::Returned; });
    CHECK(ledger.empty());

    // What may be offered for moving.
    CHECK(CanOffer(false, false, false, true));
    CHECK(!CanOffer(true, false, false, false));   // quest items never
    CHECK(!CanOffer(false, true, false, true));    // favourites, with the guard on (the default)
    CHECK(CanOffer(false, true, false, false));    // ... and may be moved with it off
    CHECK(!CanOffer(false, false, true, true));    // worn by the player

    std::cout << "PASS wardrobe rules: situations (Sleep > Castle > Home > Town > Cold > Adventuring), the usual in every fight, Random pools and rolls, "
                 "empty slots, better copies, who can be dressed, and the moved-piece books"
              << std::endl;
    return 0;
}
