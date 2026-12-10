#pragma once

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "core/Mail.h"

// Care packages (DKS-65): a friend's answer to the player's letter sometimes brings one small thing from their trade,
// the game's own items from Skyrim.esm. Pure: the plugin reads the writer's job factions and hands the item over with
// the letter.
namespace keepsakes::mail
{
    enum class Trade : std::uint8_t
    {
        None = 0,
        Smith,       // JobBlacksmithFaction
        Miner,       // JobMinerFaction
        Apothecary,  // JobApothecaryFaction
        Innkeeper,   // JobInnkeeperFaction, JobInnServer
        Farmer,      // JobFarmerFaction
        Hostler,     // JobHostlerFaction
        Priest,      // JobPriestFaction
        Family,      // the player's spouse
    };

    // the job factions of Skyrim.esm that make a trade (form IDs, Skyrim.esm is never compacted)
    inline constexpr std::uint32_t kJobBlacksmith = 0x0005091D, kJobApothecary = 0x0005091C, kJobInnkeeper = 0x0005091B, kJobInnServer = 0x000DEE93,
                                   kJobFarmer = 0x00051591, kJobHostler = 0x00051593, kJobMiner = 0x00051597, kJobPriest = 0x0005159A;

    // the writer's trade from the job factions they are in; family before any trade
    Trade TradeOf(const std::vector<std::uint32_t>& a_factions, bool a_family);

    struct Gift
    {
        std::uint32_t    form = 0;   // the item, in Skyrim.esm
        std::uint32_t    count = 0;
        std::string_view line;       // the catalogue key of the line the letter says it with
    };

    // what a trade sends. A letter keeps its gift as the trade (Letter::care), so its item, count and line are read back
    // from this list
    std::optional<Gift> GiftOf(Trade a_trade);

    // the odds, in a hundred: a friend with a trade, and the spouse
    inline constexpr int kTradeChance = 20, kFamilyChance = 30;
    inline constexpr std::int32_t kFriendRank = 1;  // the relationship a friend has at least

    // the gift an answer brings, or nullopt: only an answer to keeping in touch, thanks or a gift, from a friend (or the
    // spouse) with a trade, and only when the letter's own key rolls under the odds, so the same letter always decides
    // the same way
    std::optional<Gift> CarePackage(Trigger a_trigger, Trade a_trade, std::int32_t a_rank, std::string_view a_key);
}
