#pragma once
// DHUB-19: the light the people previews are drawn in. They are drawn by the game's own inventory 3D scene, whose menu
// lights (UI3DSceneManager) are the vanilla inventory's: tinted, so fair hair and skin read darker and cooler than in the
// world. While DovahHub draws a person (and only then: the lights are put back right after), each menu light keeps its
// strength (luminance) but becomes neutral daylight white, times DovahHub.ini [Preview] PersonLightBrightness.
// PersonLight=game draws them as the game lights them. Pure rules, no game types: tests/preview-light.cpp checks them.

#include <algorithm>
#include <cmath>
#include <format>
#include <optional>
#include <string>
#include <string_view>

namespace DovahHub::PreviewLight
{
    struct Rgb
    {
        float r = 0, g = 0, b = 0;
    };

    enum class Mode
    {
        Daylight,  // neutral white at each light's own luminance (the default)
        Game,      // as the game's inventory scheme lights it
    };

    inline constexpr float kMinBrightness = 0.5f;
    inline constexpr float kMaxBrightness = 2.0f;
    inline constexpr float kDefaultBrightness = 1.0f;

    inline float Finite(float a_value) { return std::isfinite(a_value) && a_value > 0.0f ? a_value : 0.0f; }

    // Rec. 709 luminance of a linear colour.
    inline float Luminance(const Rgb& a_colour)
    {
        return 0.2126f * Finite(a_colour.r) + 0.7152f * Finite(a_colour.g) + 0.0722f * Finite(a_colour.b);
    }

    inline float ClampBrightness(float a_brightness)
    {
        return std::isfinite(a_brightness) ? std::clamp(a_brightness, kMinBrightness, kMaxBrightness) : kDefaultBrightness;
    }

    // The same strength in neutral daylight white, times the brightness. A colour with no light stays dark.
    inline Rgb Daylight(const Rgb& a_colour, float a_brightness)
    {
        const float level = Luminance(a_colour) * ClampBrightness(a_brightness);
        return { level, level, level };
    }

    inline std::optional<Mode> ParseMode(std::string_view a_text)
    {
        if (a_text == "daylight") return Mode::Daylight;
        if (a_text == "game") return Mode::Game;
        return std::nullopt;
    }

    inline const char* ModeName(Mode a_mode) { return a_mode == Mode::Game ? "game" : "daylight"; }

    // "0.82,0.80,0.95": a light's colour for the log.
    inline std::string Describe(const Rgb& a_colour) { return std::format("{:.2f},{:.2f},{:.2f}", Finite(a_colour.r), Finite(a_colour.g), Finite(a_colour.b)); }

    // How far a colour leans from white: 0 for grey, larger the more one channel stands out (max / min - 1).
    inline float Tint(const Rgb& a_colour)
    {
        const float high = (std::max)({ Finite(a_colour.r), Finite(a_colour.g), Finite(a_colour.b) });
        const float low = (std::min)({ Finite(a_colour.r), Finite(a_colour.g), Finite(a_colour.b) });
        return low > 0.0f ? high / low - 1.0f : (high > 0.0f ? 1.0f : 0.0f);
    }
}
