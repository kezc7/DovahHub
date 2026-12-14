// DHUB-91/92: the loadouts' rules (src/LoadoutState.h): saving what's held, names and keys, the cycle, the
// equip plan (busy reasons, the outfit first, a two-handed weapon taking both hands, missing parts kept and
// skipped), "best available" ammo, and the co-save round trip. No game here; never Skyrim proof.
// Build: xmake build dhub-test-loadout-state (runs it).
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "LoadoutState.h"

using namespace DovahHub::Loadouts;
using DovahHub::PlayerOutfits::Piece;

namespace
{
    Held Item(std::uint32_t form, const char* name, bool twoHanded = false, std::uint32_t enchantment = 0, bool mountedOk = true)
    {
        Held held;
        held.kind = PartKind::Item;
        held.item.form = form;
        held.item.name = name;
        held.item.enchantment = enchantment;
        held.twoHanded = twoHanded;
        held.mountedOk = mountedOk;
        return held;
    }
    Held Spell(std::uint32_t form, const char* name, bool bound = false)
    {
        Held held;
        held.kind = PartKind::Spell;
        held.item.form = form;
        held.item.name = name;
        held.bound = bound;
        return held;
    }
    Held Shout(std::uint32_t form, const char* name)
    {
        Held held = Spell(form, name);
        held.kind = PartKind::Shout;
        return held;
    }
}

int main()
{
    // Saving what's held: each hand, the ammo and the shout. An empty hand is a part; empty ammo is "leave as is".
    State state;
    auto battlemage = FromHeld({ Item(0x13989, "Steel Sword", false, 0x1A), Spell(0x1C789, "Fireball"), Held{}, Shout(0x32917, "Become Ethereal") }, "  Battlemage ");
    CHECK(battlemage.parts[0].kind == PartKind::Item && battlemage.parts[0].item.enchantment == 0x1A);
    CHECK(battlemage.parts[1].kind == PartKind::Spell && battlemage.parts[2].kind == PartKind::Keep && battlemage.parts[3].kind == PartKind::Shout);
    std::uint32_t id = 0;
    CHECK(Put(state, battlemage, &id).empty() && id == 1 && state.loadouts[0].name == "Battlemage");
    // A bow holds both hands: the left hand isn't a part of its own.
    auto archer = FromHeld({ Item(0x139A5, "Ancient Nord Bow", true), Item(0x139A5, "Ancient Nord Bow"), Item(0x1397D, "Steel Arrow"), Held{} }, "Archer");
    CHECK(archer.parts[0].twoHanded && archer.parts[1].kind == PartKind::Keep && archer.parts[2].kind == PartKind::Item && archer.parts[3].kind == PartKind::Keep);
    archer.parts[2].kind = PartKind::BestAmmo;
    CHECK(Put(state, archer, &id).empty() && id == 2);
    // An empty-handed loadout is a part too.
    auto fists = FromHeld({ Held{}, Held{}, Held{}, Held{} }, "Fists");
    CHECK(fists.parts[0].kind == PartKind::Empty && fists.parts[1].kind == PartKind::Empty);
    std::cout << "PASS saving what's held: hands, ammo and shout, an empty hand kept, a bow's left hand not a part" << std::endl;

    // Names: trimmed, unique in any case; a loadout needs at least one part; parts fit their slots.
    CHECK(Put(state, FromHeld({ Held{}, Held{}, Held{}, Held{} }, "battlemage")) == "Another loadout has that name.");
    CHECK(Put(state, Loadout{ 0, "   " }) == "Name the loadout.");
    CHECK(Put(state, Loadout{ 0, "Nothing" }) == "A loadout needs at least one part.");
    Loadout wrong{ 0, "Wrong" };
    wrong.parts[0].kind = PartKind::Shout;
    CHECK(Put(state, wrong) == "That part doesn't fit there.");
    wrong.parts[0].kind = PartKind::BestAmmo;
    CHECK(Put(state, wrong) == "That part doesn't fit there.");
    CHECK(IdByName(state, "ARCHER") == 2 && IdByName(state, "nobody") == 0);
    Loadout gone = state.loadouts[0];
    gone.id = 99;
    CHECK(Put(state, gone) == "That loadout no longer exists.");
    // Replacing keeps the id; the cap holds.
    auto renamed = state.loadouts[0];
    renamed.name = "Spellsword";
    CHECK(Put(state, renamed, &id).empty() && id == 1 && Find(state, 1)->name == "Spellsword" && state.loadouts.size() == 2);
    // Changing a loadout's right hand to a two-handed weapon clears any leftover left-hand part.
    {
        State edit;
        auto mix = FromHeld({ Item(0x13989, "Steel Sword"), Spell(0x1C789, "Fireball"), Held{}, Held{} }, "Mix");
        CHECK(Put(edit, mix, &id).empty());
        auto edited = *Find(edit, id);
        edited.parts[0] = FromHeld({ Item(0x139A5, "Ancient Nord Bow", true), Held{}, Held{}, Held{} }, "Tmp").parts[0];
        CHECK(Put(edit, edited).empty() && Find(edit, id)->parts[0].twoHanded && Find(edit, id)->parts[1].kind == PartKind::Keep);
    }
    {
        State full;
        for (std::size_t i = 0; i < kMaxLoadouts; ++i) CHECK(Put(full, FromHeld({ Item(1, "Dagger"), Held{}, Held{}, Held{} }, "L" + std::to_string(i))).empty());
        CHECK(Put(full, FromHeld({ Item(1, "Dagger"), Held{}, Held{}, Held{} }, "One more")) == "That's as many loadouts as a character can keep.");
    }
    std::cout << "PASS names are unique in any case, a loadout has a part, parts fit their slots, and the cap holds" << std::endl;

    // Keys: exact modifiers; a key moves to the newest loadout; the cycle key is its own and wraps.
    state.cycleKey = { 0x26, false, false, false, "L" };
    auto one = *Find(state, 1);
    one.key = { 0x02, false, false, false, "1" };
    CHECK(Put(state, one).empty());
    auto two = *Find(state, 2);
    two.key = { 0x02, false, false, false, "1" };
    CHECK(Put(state, two).empty() && Find(state, 1)->key.code == 0 && Find(state, 2)->key.code == 0x02);
    two.key = { 0x26, false, false, false, "L" };
    CHECK(Put(state, two) == "That key is the Next loadout key.");
    CHECK(ForKey(state, 0x02, false, false, false) == 2 && ForKey(state, 0x02, true, false, false) == 0 && ForKey(state, 0x26, false, false, false) == UINT32_MAX);
    CHECK(ForKey(state, 0x03, false, false, false) == 0);
    CHECK(BareKey(state.cycleKey) && !BareKey(Key{}));
    auto chord = state.cycleKey;
    chord.ctrl = true;
    CHECK(!BareKey(chord));
    CHECK(Next(state, 0) == 1 && Next(state, 1) == 2 && Next(state, 2) == 1 && Next(State{}, 0) == 0);
    std::cout << "PASS keys need their exact modifiers, belong to one loadout, never the cycle key's; the cycle wraps" << std::endl;

    // The plan: busy reasons first, then the outfit, right, left, ammo, voice; missing parts skipped, not dropped.
    const Situation calm{};
    Availability all;
    auto plan = MakePlan(*Find(state, 1), all, calm, false);
    CHECK(plan.busy.empty() && plan.steps.size() == 3 && plan.steps[0].kind == StepKind::EquipItem && plan.steps[0].slot == Slot::Right);
    CHECK(plan.steps[1].kind == StepKind::EquipSpell && plan.steps[1].slot == Slot::Left && plan.steps[2].kind == StepKind::EquipShout);
    auto dressed = *Find(state, 1);
    dressed.outfit = 3;
    plan = MakePlan(dressed, all, calm, true);
    CHECK(plan.steps.size() == 4 && plan.steps[0].kind == StepKind::Outfit);
    CHECK(MakePlan(dressed, all, calm, false).steps.size() == 3);  // an outfit that's gone is left out
    Situation busy;
    busy.killMove = true;
    CHECK(MakePlan(*Find(state, 1), all, busy, false).busy == "Not during a kill move." && MakePlan(*Find(state, 1), all, busy, false).steps.empty());
    busy = {};
    busy.staggered = true;
    CHECK(MakePlan(*Find(state, 1), all, busy, false).busy == "Not while you're staggered.");
    busy = {};
    busy.attacking = true;
    CHECK(MakePlan(*Find(state, 1), all, busy, false).busy == "Not in the middle of a swing or a cast.");
    busy = {};
    busy.loading = true;
    CHECK(!MakePlan(*Find(state, 1), all, busy, false).busy.empty());
    // Mounted: a spell in hand, or a two-handed melee weapon, can't be used; a bow can.
    busy = {};
    busy.mounted = true;
    CHECK(MakePlan(*Find(state, 1), all, busy, false).busy == "Not on horseback: Fireball can't be used mounted.");
    CHECK(MakePlan(*Find(state, 2), all, busy, false).busy.empty());
    auto greatsword = FromHeld({ Item(0x13987, "Steel Greatsword", true, 0, false), Held{}, Held{}, Held{} }, "Greatsword");
    CHECK(MakePlan(greatsword, all, busy, false).busy == "Not on horseback: Steel Greatsword can't be used mounted.");
    // A two-handed right hand leaves the left alone even if a left part was set by hand.
    auto bow = *Find(state, 2);
    bow.parts[1].kind = PartKind::Empty;
    plan = MakePlan(bow, all, calm, false);
    CHECK(plan.steps.size() == 2 && plan.steps[0].slot == Slot::Right && plan.steps[1].kind == StepKind::BestAmmo);
    // A part that isn't carried (or known) is skipped and named, and stays in the loadout.
    Availability noSpell;
    noSpell.present[1] = false;
    plan = MakePlan(*Find(state, 1), noSpell, calm, false);
    CHECK(plan.steps.size() == 2 && plan.skipped.size() == 1 && plan.skipped[0] == "Fireball" && Find(state, 1)->parts[1].kind == PartKind::Spell);
    auto unresolved = *Find(state, 1);
    unresolved.parts[0].item.unresolved = true;
    CHECK(MakePlan(unresolved, all, calm, false).skipped.size() == 1);
    // Empty hands are steps; ammo and shout left as they are aren't.
    plan = MakePlan(fists, all, calm, false);
    CHECK(plan.steps.size() == 2 && plan.steps[0].kind == StepKind::EmptyHand && plan.steps[1].kind == StepKind::EmptyHand && plan.steps[1].slot == Slot::Left);
    std::cout << "PASS the plan: busy reasons, outfit first, a bow takes both hands, mounted rules, missing parts skipped and kept" << std::endl;

    // Best available ammo: the right kind, the most damage, then the most carried.
    const std::vector<AmmoChoice> quiver{ { 1, 7, false, 40 }, { 2, 12, false, 3 }, { 3, 20, true, 10 }, { 4, 12, false, 30 }, { 5, 99, false, 0 } };
    CHECK(BestAmmo(quiver, false) == 3 && BestAmmo(quiver, true) == 2 && BestAmmo({}, false) == -1 && BestAmmo({ { 1, 7, false, 4 } }, true) == -1);
    std::cout << "PASS best available ammo: arrows for a bow, bolts for a crossbow, most damage, then most carried" << std::endl;

    // The co-save: the same state back; anything malformed refused whole.
    state.loadouts[0].temporary = true;
    state.last = 2;
    const auto text = Encode(state);
    State loaded;
    CHECK(Decode(text, loaded) && Encode(loaded) == text && loaded.loadouts.size() == 2 && loaded.loadouts[0].temporary && loaded.cycleKey.code == 0x26);
    CHECK(loaded.loadouts[0].parts[0].item.enchantment == 0x1A && loaded.loadouts[1].parts[0].twoHanded && loaded.loadouts[1].parts[2].kind == PartKind::BestAmmo);
    State untouched = loaded;
    for (const auto& bad : { std::string("{"), std::string("[]"), std::string(R"({"nextId":1,"loadouts":[{"id":1,"name":"A","parts":[]}]})"),
                             std::string(R"({"nextId":3,"loadouts":[{"id":1,"name":"A","parts":[{"kind":4},{"kind":0},{"kind":0},{"kind":0}]}]})"),
                             std::string(R"({"nextId":3,"loadouts":[{"id":1,"name":"A","parts":[{"kind":0},{"kind":0},{"kind":0},{"kind":0}]},{"id":1,"name":"B","parts":[{"kind":0},{"kind":0},{"kind":0},{"kind":0}]}]})"),
                             std::string(R"({"nextId":1,"loadouts":[{"id":5,"name":"A","parts":[{"kind":0},{"kind":0},{"kind":0},{"kind":0}]}]})") }) {
        CHECK(!Decode(bad, loaded));
    }
    CHECK(Encode(loaded) == Encode(untouched));
    // Remove forgets the cycle's place when it was that one.
    CHECK(Remove(loaded, 2) && loaded.last == 0 && !Remove(loaded, 2));
    std::cout << "PASS the co-save round trip, and a malformed record changes nothing" << std::endl;

    // DHUB-245: a name of 27 x U+9F8D (81 bytes) is cut on a whole character (78 bytes), and the record, with a second,
    // good, keyed loadout, comes back whole. A record an older build wrote (the name cut in two, written with U+FFFD:
    // 81 bytes) loads with that name cut again and the other loadout and its key kept.
    {
        std::string dragons;
        for (int i = 0; i < 27; ++i) dragons += "\xE9\xBE\x8D";
        const auto kept = dragons.substr(0, 78);
        CHECK(dragons.size() == 81);
        State two;
        auto good = FromHeld({ Item(0x13989, "Steel Sword"), Held{}, Held{}, Held{} }, "Good");
        good.key = { 0x02, false, false, false, "1" };
        CHECK(Put(two, good).empty());
        CHECK(Put(two, FromHeld({ Item(0x139A5, "Ancient Nord Bow", true), Held{}, Held{}, Held{} }, dragons), &id).empty() && Find(two, id)->name == kept);
        State back;
        CHECK(Decode(Encode(two), back) && back.loadouts.size() == 2 && Encode(back) == Encode(two));
        CHECK(back.loadouts[0].name == "Good" && back.loadouts[0].key.code == 0x02 && back.loadouts[1].name == kept);
        auto written = Encode(two);
        written.replace(written.find(kept), kept.size(), kept + "\xEF\xBF\xBD");
        State recovered;
        CHECK(Decode(written, recovered) && recovered.loadouts.size() == 2 && recovered.loadouts[0].key.code == 0x02 && recovered.loadouts[1].name == kept);
        // a part's item name and a key's name are cut on whole characters too
        std::string longName;
        for (int i = 0; i < 200; ++i) longName += "\xE9\xBE\x8D";
        auto named = Encode(two);
        named.replace(named.find("Steel Sword"), 11, longName);
        CHECK(Decode(named, recovered) && recovered.loadouts[0].parts[0].item.name == longName.substr(0, 510));
        std::string keyName = longName.substr(0, 45);
        DovahHub::Utf8::CutTo(keyName, 40);
        CHECK(keyName == longName.substr(0, 39));
    }
    std::cout << "PASS DHUB-245: a long name in any language is cut on a whole character, and an older record with one loads whole" << std::endl;

    // DHUB-251: at the limit, a new loadout with another's key is refused, and that key stays where it was.
    {
        State full;
        for (std::size_t i = 0; i < kMaxLoadouts; ++i) CHECK(Put(full, FromHeld({ Item(1, "Dagger"), Held{}, Held{}, Held{} }, "L" + std::to_string(i))).empty());
        auto keyed = *Find(full, 1);
        keyed.key = { 0x03, false, false, false, "2" };
        CHECK(Put(full, keyed).empty());
        const auto before = Encode(full);
        auto extra = FromHeld({ Item(1, "Dagger"), Held{}, Held{}, Held{} }, "One more");
        extra.key = { 0x03, false, false, false, "2" };
        CHECK(Put(full, extra) == "That's as many loadouts as a character can keep.");
        CHECK(Encode(full) == before && Find(full, 1)->key.code == 0x03);
    }
    std::cout << "PASS DHUB-251: a loadout refused at the limit changes nothing, its key's owner included" << std::endl;
    return 0;
}
