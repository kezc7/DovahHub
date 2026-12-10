#include "core/CarePackage.h"

#include <algorithm>
#include <array>

namespace keepsakes::mail
{
    namespace
    {
        struct Row
        {
            Trade            trade;
            Gift             gift;
        };
        // Skyrim.esm's own items (tools/esp/scan_plugin.py): small things a person of that trade would have to hand
        constexpr std::array<Row, 8> kGifts{ {
            { Trade::Smith, { 0x0005ACE4, 3, "I've put a few iron ingots from the forge in with this. Good iron is never wasted." } },      // IngotIron
            { Trade::Miner, { 0x0005ACE4, 2, "There's some iron from the mine in with this. It's honest metal." } },                       // IngotIron
            { Trade::Apothecary, { 0x0003EADD, 2, "I've put in two healing draughts of my own making. Keep them for the bad days." } },  // RestoreHealth01
            { Trade::Innkeeper, { 0x00034C5D, 1, "There's a bottle of mead in with this, on the house." } },                               // FoodMead
            { Trade::Farmer, { 0x00064B41, 3, "I've sent some of this year's potatoes with this letter. Eat them while they're good." } },   // FoodPotato
            { Trade::Hostler, { 0x00064B40, 3, "There are a few carrots in with this, for your horse. If you haven't one, they're yours." } },  // FoodCarrot
            { Trade::Priest, { 0x0003EADD, 1, "I've put in a healing draught, with the blessing of the Divines." } },                       // RestoreHealth01
            { Trade::Family, { 0x00064B3D, 1, "There's a sweetroll in with this letter. Don't let it go stale." } },                        // FoodSweetroll
        } };

        // FNV-1a, so a letter's roll never changes between loads or builds
        std::uint32_t Hash(std::string_view a_text)
        {
            std::uint32_t h = 2166136261u;
            for (const auto c : a_text) {
                h ^= static_cast<unsigned char>(c);
                h *= 16777619u;
            }
            return h;
        }
    }

    Trade TradeOf(const std::vector<std::uint32_t>& a_factions, bool a_family)
    {
        if (a_family) return Trade::Family;
        const auto in = [&](std::uint32_t a_id) { return std::ranges::find(a_factions, a_id) != a_factions.end(); };
        if (in(kJobBlacksmith)) return Trade::Smith;
        if (in(kJobApothecary)) return Trade::Apothecary;
        if (in(kJobInnkeeper) || in(kJobInnServer)) return Trade::Innkeeper;
        if (in(kJobPriest)) return Trade::Priest;
        if (in(kJobHostler)) return Trade::Hostler;
        if (in(kJobFarmer)) return Trade::Farmer;
        if (in(kJobMiner)) return Trade::Miner;
        return Trade::None;
    }

    std::optional<Gift> GiftOf(Trade a_trade)
    {
        for (const auto& row : kGifts)
            if (row.trade == a_trade) return row.gift;
        return std::nullopt;
    }

    std::optional<Gift> CarePackage(Trigger a_trigger, Trade a_trade, std::int32_t a_rank, std::string_view a_key)
    {
        if (a_trigger != Trigger::ReplyKeepInTouch && a_trigger != Trigger::ReplyThank && a_trigger != Trigger::ReplyGift) return std::nullopt;
        const auto gift = GiftOf(a_trade);
        if (!gift) return std::nullopt;
        const bool family = a_trade == Trade::Family;
        if (!family && a_rank < kFriendRank) return std::nullopt;
        const int chance = family ? kFamilyChance : kTradeChance;
        if (static_cast<int>(Hash(a_key) % 100u) >= chance) return std::nullopt;
        return gift;
    }
}
