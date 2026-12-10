#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// What the overlay shows, as the game thread works it out each frame, and what the overlay's own update
// does to its movie to show it. The game thread fills a Snapshot from the actors and the camera; the
// overlay's update, on whatever thread the game runs it, reads only the latest finished Snapshot (through
// a TripleBuffer) and its movie. Plan is the whole decision, so it can be tested without the game.
namespace dovah::core::overlay
{
    inline constexpr std::size_t kSlots = 64;

    struct Number
    {
        std::uint32_t serial{};   // 0: no number in this slot; a new number gets a new serial
        std::uint32_t target{};   // the target's FormID (the self-test reads it)
        std::string text;
        std::string label;
        std::string labelFont;    // empty for the game's own font
        std::uint32_t colour{};   // 0xRRGGBB
        bool visible{};           // false: in the movie but hidden (too far, behind the camera)
        bool top{};               // the player's own: drawn above everyone else's
        float x{};                // 0..1 across the movie's visible frame
        float y{};                // 0..1 down it
        float dx{};               // movie pixels added after: the offsets and the animation
        float dy{};
        float scale{ 1.0F };
        float alpha{};
    };

    struct Marker
    {
        bool visible{};
        std::uint32_t colour{};
        float alpha{};
        float scale{ 1.0F };
    };

    // DDA-45: the fight readout in the top right corner: "38 DPS" over "3410 / 1:42". Fixed-size text, so filling and
    // drawing it never allocates.
    struct Readout
    {
        bool visible{};
        float alpha{};
        std::array<char, 16> value{};      // the DPS figure
        std::array<char, 24> label{};      // "DPS" in the language
        std::array<char, 32> labelFont{};  // empty for the game's own font
        std::array<char, 32> detail{};     // the fight's damage and length
    };

    struct Snapshot
    {
        std::uint64_t frame{};    // the game frame that made it, counting from 1
        std::array<Number, kSlots> numbers{};
        Marker marker{};
        Readout readout{};
    };

    // what the overlay's movie holds now; only the overlay's update touches it
    struct Drawn
    {
        std::array<std::uint32_t, kSlots> serial{};
        bool marker{};
        bool readout{};
    };

    // fills a fixed-size text field, cutting what doesn't fit; always ends in a 0
    template <std::size_t N>
    void SetText(std::array<char, N>& field, std::string_view text) noexcept
    {
        const auto count = (std::min)(text.size(), N - 1);
        for (std::size_t i = 0; i < count; ++i) field[i] = text[i];
        field[count] = '\0';
    }

    // DDA-45: the readout's figures: the DPS rounded, and "<damage> / <m:ss>"
    [[nodiscard]] std::string ReadoutValue(double dps);
    [[nodiscard]] std::string ReadoutDetail(double dealt, float seconds);

    enum class Step : std::uint8_t
    {
        Remove,      // dovahDamage.removeNumber
        Create,      // dovahDamage.createNumber: a new number in that slot
        Place,       // dovahDamage.updateNumber
        Hide,        // dovahDamage.hideNumber
        ShowMarker,  // dovahDamage.setHitMarker
        HideMarker,  // dovahDamage.setHitMarker at no alpha
        ShowReadout, // dovahDamage.setReadout (DDA-45)
        HideReadout, // dovahDamage.setReadout at no alpha
    };

    struct Action
    {
        Step step{};
        std::size_t slot{};
    };

    struct Actions
    {
        std::array<Action, kSlots * 2 + 2> list{};
        std::size_t count{};
    };

    // The movie calls that make the movie show snapshot, given drawn, in order; drawn is updated to match.
    // Fixed size, no allocation.
    void Plan(const Snapshot& snapshot, Drawn& drawn, Actions& actions) noexcept;
}
