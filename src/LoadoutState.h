#pragma once
// DHUB-91/92: the player's loadouts, what's in the hands rather than what's worn. Pure state and rules, no game
// pointers, so tests/loadout-state.cpp checks them without Skyrim. Loadouts.cpp does the game side.
//  - A loadout names up to four parts (right hand, left hand, ammo, shout or power) and optionally one of the
//    player's outfits, put on first. Every part can be "leave as is".
//  - Items are matched as the player's outfits match armour (PlayerOutfits::Piece, FindPiece), so two copies
//    with different enchantments or tempering stay apart.
//  - A part whose item isn't carried, or whose spell isn't known, stays in the loadout and is skipped.

#ifdef max
#    undef max
#endif

#include "PlayerOutfitState.h"
#include "third_party/nlohmann/json.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace DovahHub::Loadouts
{
    inline constexpr std::size_t kMaxLoadouts = 32;
    inline constexpr std::size_t kMaxName = 80;

    enum class Slot : std::uint8_t { Right = 0, Left = 1, Ammo = 2, Voice = 3 };
    inline constexpr std::size_t kSlots = 4;

    enum class PartKind : std::uint8_t
    {
        Keep = 0,      // leave as is
        Empty = 1,     // an empty hand
        Item = 2,      // a weapon, shield, staff, torch, or ammo: a carried item
        Spell = 3,     // a spell in a hand, or a power in the voice slot
        Shout = 4,     // voice slot only
        BestAmmo = 5,  // ammo slot only: the best carried ammo for the bow or crossbow in hand
    };

    struct Part
    {
        PartKind kind = PartKind::Keep;
        PlayerOutfits::Piece item;  // Item: identity as outfits keep it. Spell/Shout: item.form is the spell or shout
        bool twoHanded = false;     // right hand: a bow, crossbow, two-handed weapon or two-handed spell (left is then not used)
        bool bound = false;         // Spell: a bound weapon spell (saved from a bound weapon in hand)
        bool mountedOk = true;      // Item: usable on horseback (a two-handed melee weapon or a staff isn't)
    };

    struct Key
    {
        std::uint32_t code = 0;  // DirectInput scan code; 0 = none
        bool shift = false, ctrl = false, alt = false;
        std::string name;  // as the page showed it: "Shift + 1"
    };

    inline bool BareKey(const Key& a_key)
    {
        return a_key.code && !a_key.shift && !a_key.ctrl && !a_key.alt;
    }

    struct Loadout
    {
        std::uint32_t id = 0;
        std::string name;
        std::array<Part, kSlots> parts{};
        std::uint32_t outfit = 0;  // one of the player's outfits (PlayerOutfits ids), put on first; 0 = none
        Key key;
        bool temporary = false;  // DHUB-92: when you sheathe after equipping it, the hands go back to what they held
    };

    struct State
    {
        std::uint32_t nextId = 1;
        std::vector<Loadout> loadouts;
        Key cycleKey;            // "Next loadout"
        std::uint32_t last = 0;  // the loadout last equipped, for the cycle
    };

    // What one hand or the ammo or voice slot holds now, as the game side reads it.
    struct Held
    {
        PartKind kind = PartKind::Empty;  // Empty, Item, Spell or Shout
        PlayerOutfits::Piece item;
        bool twoHanded = false;
        bool bound = false;
        bool mountedOk = true;
    };

    // One step of equipping, in order. The game side runs one step per pumped job, a frame apart.
    enum class StepKind : std::uint8_t { Outfit, EquipItem, EquipSpell, EquipShout, EmptyHand, BestAmmo };
    struct Step
    {
        StepKind kind = StepKind::EquipItem;
        Slot slot = Slot::Right;
        Part part;
    };

    struct Plan
    {
        std::vector<Step> steps;
        std::vector<std::string> skipped;  // names of parts that aren't carried or known
        std::string busy;                  // why it can't be equipped now; empty when it can
    };

    // What the game side knows at the moment of equipping.
    struct Situation
    {
        bool killMove = false, staggered = false, attacking = false, mounted = false, loading = false;
    };

    // Is the part there to be equipped? The game side answers from the inventory and the spell list.
    struct Availability
    {
        std::array<bool, kSlots> present{ true, true, true, true };
    };

    nlohmann::json PartJson(const Part& part);
    std::optional<Part> PartFromJson(const nlohmann::json& json, Slot slot);

    const Loadout* Find(const State& state, std::uint32_t id);
    std::uint32_t IdByName(const State& state, std::string_view name);  // any case; 0 when none
    // Adds (id 0) or replaces (same id) a loadout. Empty when done, else why not. A new loadout gets
    // state.nextId; an existing name (any case) on another id is refused.
    std::string Put(State& state, Loadout loadout, std::uint32_t* outId = nullptr);
    bool Remove(State& state, std::uint32_t id);
    // The loadout after `current` in the list (wrapping), for the "Next loadout" key; 0 when there are none.
    std::uint32_t Next(const State& state, std::uint32_t current);
    // The loadout a key press equips (exact modifiers), the cycle key as UINT32_MAX, or 0.
    std::uint32_t ForKey(const State& state, std::uint32_t code, bool shift, bool ctrl, bool alt);
    // A loadout made from what's held now (each hand, ammo, voice). An empty hand is saved as "empty".
    Loadout FromHeld(const std::array<Held, kSlots>& held, std::string name);
    // The steps that equip a loadout, or why not now. A two-handed right hand drops the left hand's part;
    // the outfit (when there is one and present) comes first, then right, left, ammo, voice.
    Plan MakePlan(const Loadout& loadout, const Availability& availability, const Situation& situation, bool outfitPresent);
    // Index of the best ammo for the weapon in hand: arrows for a bow, bolts for a crossbow, highest damage,
    // then most carried. -1 when none fits.
    struct AmmoChoice { std::uint32_t form = 0; float damage = 0; bool bolt = false; int count = 0; };
    int BestAmmo(const std::vector<AmmoChoice>& carried, bool crossbow);

    std::string Encode(const State& state);
    bool Decode(std::string_view text, State& state);
}
