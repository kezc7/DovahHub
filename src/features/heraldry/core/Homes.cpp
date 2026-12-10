#include "core/Homes.h"

#include <algorithm>
#include <charconv>

namespace dovah::homes
{
    namespace
    {
        // tools/homes/spots.py on Skyrim.esm, Update.esm, Dawnguard.esm, HearthFires.esm and Dragonborn.esm (SE 1.6.1170)
        constexpr std::array<std::string_view, 6> kLakeviewWalls{ "HearthFires.esm|0x003159", "HearthFires.esm|0x00316E", "HearthFires.esm|0x003243",
                                                                  "HearthFires.esm|0x003B50", "HearthFires.esm|0x003B66", "HearthFires.esm|0x003B69" };
        constexpr std::array<std::string_view, 6> kWindstadWalls{ "HearthFires.esm|0x012053", "HearthFires.esm|0x012674", "HearthFires.esm|0x012677",
                                                                  "HearthFires.esm|0x01267E", "HearthFires.esm|0x0126A0", "HearthFires.esm|0x0126BC" };
        constexpr std::array<std::string_view, 6> kHeljarchenWalls{ "HearthFires.esm|0x016DFB", "HearthFires.esm|0x017410", "HearthFires.esm|0x017413",
                                                                    "HearthFires.esm|0x01741A", "HearthFires.esm|0x01743C", "HearthFires.esm|0x017458" };

        const std::array<Spot, 9> kSpots{ {
            // the ground floor's west wall (WRIntWallStr01Low), facing into the room
            { "WhiterunBreezehome", "Skyrim.esm|0x165A8", -593.0f, -278.0f, 269.0f, 90.0f, {} },
            // a plain wall (RifRmSmBaseWall01) on the lower floor
            { "RiftenHoneyside", "Skyrim.esm|0x16BDD", -72.0f, 234.0f, 41.0f, 90.0f, {} },
            // a plain wall (SMdAWallSol02) on the entrance floor
            { "SolitudeProudspireManor", "Skyrim.esm|0x16A06", 514.0f, -1136.0f, -51.0f, 180.0f, {} },
            // the Dwemer room's west wall, beside the mounted slaughterfish (the walls are curved room pieces)
            { "MarkarthVlindrelHall", "Skyrim.esm|0x16DFA", -3056.0f, 703.0f, 413.0f, 90.0f, {} },
            // a stone wall (WHIntWoodWallKitStoneWall01) on the ground floor
            { "WindhelmHjerim", "Skyrim.esm|0x16778", 1672.7f, -1708.6f, 157.0f, 0.0f, {} },
            // measured: the plaque alcove's west wall, south of the plaques, 180 above the floor where it stands upright
            { "DLC2RRSeverinHouse", "Dragonborn.esm|0x17EBE", -1622.0f, 315.0f, -204.0f, 90.0f, {} },
            // measured: the main hall's right wall, between two of its posts, 205 above the floor
            { "BYOHHouse1Falkreath", "HearthFires.esm|0x2FEC", 353.0f, -128.0f, 205.0f, 270.0f, kLakeviewWalls },
            { "BYOHHouse2Hjaalmarch", "HearthFires.esm|0x11CB3", 353.0f, -128.0f, 205.0f, 270.0f, kWindstadWalls },
            { "BYOHHouse3Pale", "HearthFires.esm|0x16A56", 353.0f, -128.0f, 205.0f, 270.0f, kHeljarchenWalls },
        } };
    }

    std::span<const Spot> Spots() { return kSpots; }

    const Spot* SpotForCell(std::string_view a_cell)
    {
        const auto want = ParseFormKey(a_cell);
        if (!want) return nullptr;
        for (const auto& spot : kSpots) {
            const auto key = ParseFormKey(spot.cell);
            if (key && key->id == want->id && key->file.size() == want->file.size() &&
                std::equal(key->file.begin(), key->file.end(), want->file.begin(), [](char a, char b) { return (a | 0x20) == (b | 0x20); }))
                return &spot;
        }
        return nullptr;
    }

    std::optional<FormKey> ParseFormKey(std::string_view a_key)
    {
        const auto bar = a_key.find('|');
        if (bar == std::string_view::npos || bar == 0) return std::nullopt;
        auto digits = a_key.substr(bar + 1);
        if (digits.starts_with("0x") || digits.starts_with("0X")) digits.remove_prefix(2);
        std::uint32_t id = 0;
        const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), id, 16);
        if (error != std::errc{} || end != digits.data() + digits.size() || digits.empty() || id > 0xFFFFFF) return std::nullopt;
        return FormKey{ a_key.substr(0, bar), id };
    }

    std::vector<std::uint8_t> WritePackedStands(const PackedStands& a_cells)
    {
        std::vector<std::uint8_t> bytes;
        bytes.reserve(a_cells.size() * 4);
        for (const auto id : a_cells) {
            for (int i = 0; i < 4; ++i) bytes.push_back(static_cast<std::uint8_t>(id >> (8 * i)));
        }
        return bytes;
    }

    std::optional<PackedStands> ReadPackedStands(std::span<const std::uint8_t> a_bytes, std::uint32_t a_version)
    {
        if (a_version != kPackedStandsVersion || a_bytes.size() % 4 != 0 || a_bytes.size() / 4 > kMaxPackedStands) return std::nullopt;
        PackedStands cells;
        for (std::size_t at = 0; at < a_bytes.size(); at += 4) {
            std::uint32_t id = 0;
            for (int i = 0; i < 4; ++i) id |= static_cast<std::uint32_t>(a_bytes[at + i]) << (8 * i);
            if (!id || !cells.insert(id).second) return std::nullopt;
        }
        return cells;
    }
}
