// The home banners' spots (DHR-31): one per home, in the home's own cell, and the Hearthfire halls tied to their walls.
#include <cmath>
#include <set>
#include <string>

#include "Harness.h"
#include "core/Homes.h"

using namespace dovah::homes;

TEST("homes: nine homes, one spot each, every cell different")
{
    const auto spots = Spots();
    CHECK(spots.size() == 9);
    std::set<std::string> cells;
    for (const auto& s : spots) {
        CHECK(ParseFormKey(s.cell).has_value());
        cells.insert(std::string(s.cell));
        CHECK(std::isfinite(s.x) && std::isfinite(s.y) && std::isfinite(s.z));
        CHECK(s.heading >= 0.0f && s.heading < 360.0f);
        CHECK(SpotForCell(s.cell) == &s);
    }
    CHECK(cells.size() == spots.size());
}

TEST("homes: only the Hearthfire halls wait for a wall, and every wall is in HearthFires.esm")
{
    for (const auto& s : Spots()) {
        const bool hearthfire = std::string_view(s.home).starts_with("BYOHHouse");
        CHECK(s.anchors.empty() != hearthfire);
        for (const auto& wall : s.anchors) {
            const auto key = ParseFormKey(wall);
            CHECK(key && key->file == "HearthFires.esm");
        }
    }
}

TEST("homes: form keys parse and compare without case on the file")
{
    const auto key = ParseFormKey("Skyrim.esm|0x165A8");
    CHECK(key && key->file == "Skyrim.esm" && key->id == 0x165A8);
    CHECK(ParseFormKey("Skyrim.esm|165A8").has_value());
    CHECK(!ParseFormKey("Skyrim.esm").has_value());
    CHECK(!ParseFormKey("|0x10").has_value());
    CHECK(!ParseFormKey("Skyrim.esm|0xZZ").has_value());
    CHECK(!ParseFormKey("Skyrim.esm|0x1000000").has_value());
    CHECK(SpotForCell("skyrim.esm|0x165a8") != nullptr);
    CHECK(SpotForCell("Skyrim.esm|0x165A9") == nullptr);
}

TEST("homes: taken-down stands are kept per cell in the co-save")
{
    const PackedStands packed{ 0x03000ABCu, 0xFE123456u };
    const auto bytes = WritePackedStands(packed);
    CHECK(bytes == (std::vector<std::uint8_t>{ 0xBC, 0x0A, 0x00, 0x03, 0x56, 0x34, 0x12, 0xFE }));
    const auto loaded = ReadPackedStands(bytes, kPackedStandsVersion);
    CHECK(loaded && *loaded == packed);
    CHECK(loaded && !loaded->contains(0x03000ABDu));
    CHECK(ReadPackedStands({}, kPackedStandsVersion) == PackedStands{});
}

TEST("homes: malformed packed stand records are refused")
{
    const auto bytes = WritePackedStands({ 0x01000001u });
    CHECK(!ReadPackedStands(bytes, kPackedStandsVersion + 1));
    CHECK(!ReadPackedStands(std::span(bytes).first(3), kPackedStandsVersion));
    CHECK(!ReadPackedStands(WritePackedStands({ 0 }), kPackedStandsVersion));
    const std::vector<std::uint8_t> duplicate{ 1, 0, 0, 1, 1, 0, 0, 1 };
    CHECK(!ReadPackedStands(duplicate, kPackedStandsVersion));
    const std::vector<std::uint8_t> oversized((kMaxPackedStands + 1) * 4);
    CHECK(!ReadPackedStands(oversized, kPackedStandsVersion));
}
