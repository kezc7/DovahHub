#pragma once
// DHUB-191: numbers that cross into the page or into an integer. std::to_chars and std::format write "nan" and "inf",
// which make a hand-built script a syntax error, and casting a double that is NaN or out of range to an integer is
// undefined. These give a fallback instead. No game types here, so tests/safe-number.cpp checks them.
#include <charconv>
#include <cmath>
#include <concepts>
#include <limits>
#include <string>

namespace DovahHub::SafeNumber
{
    // Shortest text with up to a_digits significant digits, as before; "0" for NaN or infinity.
    inline std::string Text(double a_value, int a_digits = 6)
    {
        if (!std::isfinite(a_value)) return "0";
        char buffer[40]{};
        const auto [end, error] = std::to_chars(buffer, buffer + sizeof(buffer), a_value, std::chars_format::general, a_digits);
        return error == std::errc{} ? std::string(buffer, end) : std::string("0");
    }

    // DHUB-191: a record value for a page script, "0" for one that isn't finite (std::to_chars wrote nan or inf, which
    // broke the whole script). DHUB-195: moved here from hub/Museum.inc, unchanged.
    inline std::string FormatRecordValue(float value)
    {
        return Text(value);
    }

    // a_value rounded to a_places decimals, or a_fallback when it isn't finite.
    inline double Rounded(double a_value, int a_places, double a_fallback = 0.0)
    {
        if (!std::isfinite(a_value)) return a_fallback;
        const double scale = std::pow(10.0, a_places);
        const double rounded = std::round(a_value * scale) / scale;
        return std::isfinite(rounded) ? rounded : a_value;
    }

    // a_value truncated toward zero into I, clamped to I's range; a_fallback for NaN. Infinity clamps like any big value.
    template <std::integral I>
    I ToInt(double a_value, I a_fallback = 0)
    {
        if (std::isnan(a_value)) return a_fallback;
        constexpr double low = static_cast<double>((std::numeric_limits<I>::min)());
        constexpr double high = static_cast<double>((std::numeric_limits<I>::max)());
        if (a_value <= low) return (std::numeric_limits<I>::min)();
        if (a_value >= high) return (std::numeric_limits<I>::max)();
        return static_cast<I>(a_value);
    }
}
