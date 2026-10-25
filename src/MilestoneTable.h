#pragma once
// Milestones: each follows a vanilla General Stats counter. The DLL sends this table to the
// page with the Stats snapshot, and Your Story uses it to notice a tier being earned.
// No game types, so tests/milestone-table.cpp can use it directly.
#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

namespace DovahHub::Milestones
{
    inline constexpr const char* kNumerals[] = { "I", "II", "III", "IV", "V" };

    struct Milestone
    {
        std::string_view group, title, counter;
        std::array<std::uint32_t, 5> tiers;  // rising; unused tiers are 0
        std::string_view text;               // what it counts, for the card
        std::string_view noun;               // for Your Story: "with 150 places discovered"

        std::size_t Count() const
        {
            std::size_t n = 0;
            while (n < tiers.size() && tiers[n]) ++n;
            return n;
        }
        // How many tiers this value has reached.
        std::size_t Reached(std::uint32_t value) const
        {
            std::size_t n = 0;
            while (n < Count() && value >= tiers[n]) ++n;
            return n;
        }
    };

    inline constexpr std::array<Milestone, 44> kTable{ {
        { "Exploration", "Wanderer", "Locations Discovered", { 25, 75, 150, 250, 350 }, "Places you have discovered.", "places discovered" },
        { "Exploration", "Delver", "Dungeons Cleared", { 5, 20, 50, 100, 150 }, "Dungeons you have cleared.", "dungeons cleared" },
        { "Exploration", "Stone Seeker", "Standing Stones Found", { 3, 7, 13 }, "Standing stones you have found.", "standing stones found" },
        { "Exploration", "Long Road", "Days Passed", { 30, 100, 365, 730 }, "Days since you arrived in Skyrim.", "days in Skyrim" },
        { "Exploration", "Treasure Hunter", "Chests Looted", { 50, 200, 500, 1000 }, "Chests you have looted.", "chests looted" },
        { "Combat", "Warrior", "People Killed", { 25, 100, 300, 750 }, "People you have killed.", "people killed" },
        { "Combat", "Hunter", "Animals Killed", { 25, 100, 300, 600 }, "Animals you have killed.", "animals killed" },
        { "Combat", "Monster Slayer", "Creatures Killed", { 25, 100, 300, 600 }, "Creatures you have killed.", "creatures killed" },
        { "Combat", "Grave Warden", "Undead Killed", { 25, 100, 300, 600 }, "Undead you have put to rest.", "undead put to rest" },
        { "Combat", "Daedra Bane", "Daedra Killed", { 5, 25, 75, 150 }, "Daedra you have banished.", "daedra banished" },
        { "Combat", "Machine Breaker", "Automatons Killed", { 5, 25, 75, 150 }, "Dwarven automatons you have destroyed.", "automatons destroyed" },
        { "Combat", "Assassin", "Sneak Attacks", { 10, 50, 200, 500 }, "Sneak attacks you have landed.", "sneak attacks" },
        { "Combat", "Brawler", "Brawls Won", { 1, 5, 10 }, "Fist fights you have won.", "brawls won" },
        { "Magic", "Dragon Hunter", "Dragon Souls Collected", { 1, 10, 25, 50 }, "Dragon souls you have taken.", "dragon souls taken" },
        { "Magic", "Tongue", "Words Of Power Learned", { 3, 10, 20, 30 }, "Words of power you have learned.", "words of power learned" },
        { "Magic", "Voice", "Times Shouted", { 25, 100, 500, 1000 }, "Times you have shouted.", "shouts" },
        { "Magic", "Spellbinder", "Spells Learned", { 10, 30, 60, 100 }, "Spells you have learned.", "spells learned" },
        { "Magic", "Soul Trapper", "Souls Trapped", { 5, 25, 100, 250 }, "Souls you have trapped.", "souls trapped" },
        { "Magic", "Enchanter", "Magic Items Made", { 5, 25, 75, 150 }, "Items you have enchanted.", "items enchanted" },
        { "Crafting", "Weaponsmith", "Weapons Made", { 5, 25, 75, 150 }, "Weapons you have forged.", "weapons forged" },
        { "Crafting", "Armourer", "Armor Made", { 5, 25, 75, 150 }, "Armour you have forged.", "pieces of armour forged" },
        { "Crafting", "Whetstone", "Weapons Improved", { 10, 50, 150, 300 }, "Weapons you have improved.", "weapons improved" },
        { "Crafting", "Workbench", "Armor Improved", { 10, 50, 150, 300 }, "Armour you have improved.", "pieces of armour improved" },
        { "Crafting", "Alchemist", "Potions Mixed", { 10, 50, 150, 300 }, "Potions you have made.", "potions made" },
        { "Crafting", "Poisoner", "Poisons Mixed", { 5, 25, 75 }, "Poisons you have made.", "poisons made" },
        { "Crafting", "Forager", "Ingredients Harvested", { 50, 250, 750, 1500 }, "Ingredients you have gathered.", "ingredients gathered" },
        { "Crafting", "Nirnroot", "Nirnroots Found", { 1, 10, 30 }, "Nirnroots you have found.", "nirnroots found" },
        { "Quests", "Hero", "Quests Completed", { 10, 50, 100, 200 }, "Quests you have completed.", "quests completed" },
        { "Quests", "Errand Runner", "Misc Objectives Completed", { 10, 50, 150, 300 }, "Small jobs you have finished.", "small jobs finished" },
        { "Quests", "Guild Master", "Questlines Completed", { 1, 3, 6 }, "Questlines you have seen through.", "questlines seen through" },
        { "Quests", "Daedric Favour", "Daedric Quests Completed", { 1, 5, 10, 15 }, "Daedric quests you have completed.", "Daedric quests completed" },
        { "Quests", "Reader", "Books Read", { 10, 50, 150, 300 }, "Books you have read.", "books read" },
        { "Quests", "Student", "Skill Books Read", { 5, 25, 75, 150 }, "Skill books you have read.", "skill books read" },
        { "Quests", "Rising Star", "Skill Increases", { 50, 200, 500, 1000 }, "Times your skills have gone up.", "skill increases" },
        { "Life", "Wealthy", "Most Gold Carried", { 1000, 10000, 50000, 100000 }, "The most gold you have carried at once.", "gold carried at once" },
        { "Life", "Homeowner", "Houses Owned", { 1, 3, 6 }, "Houses you own.", "houses owned" },
        { "Life", "Horse Master", "Horses Owned", { 1, 3, 5 }, "Horses you own.", "horses owned" },
        { "Life", "Merchant", "Barters", { 25, 100, 300, 750 }, "Trades you have made.", "trades made" },
        { "Life", "Silver Tongue", "Persuasions", { 5, 25, 75 }, "People you have talked round.", "people talked round" },
        { "Life", "Investor", "Stores Invested In", { 1, 5, 10 }, "Shops you have invested in.", "shops invested in" },
        { "Underworld", "Lockpick", "Locks Picked", { 10, 50, 150, 300 }, "Locks you have picked.", "locks picked" },
        { "Underworld", "Light Fingers", "Pockets Picked", { 5, 25, 75, 150 }, "Pockets you have picked.", "pockets picked" },
        { "Underworld", "Thief", "Items Stolen", { 25, 100, 500, 1000 }, "Things you have stolen.", "things stolen" },
        { "Underworld", "Jailbird", "Times Jailed", { 1, 5, 10 }, "Times you have been jailed.", "times jailed" },
    } };

    // Counter names compared ignoring case and punctuation ("Words of Power" == "Words Of Power").
    inline std::string Normal(std::string_view text)
    {
        std::string out;
        for (const char c : text) {
            if (std::isalnum(static_cast<unsigned char>(c))) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return out;
    }
}
