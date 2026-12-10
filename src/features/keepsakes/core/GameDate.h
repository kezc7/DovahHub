#pragma once

#include <string>
#include <string_view>

// The game's calendar in words (DKS-8, DKS-11): "17th of Frostfall" for a number of game days passed, in Keepsakes'
// language. The game's own date is the anchor (its year, month and day now, and its days passed now), so a mod that
// starts the game on another date still gets the right one. Pure.
namespace keepsakes::gamedate
{
    struct Date
    {
        int year = 201;   // of the Fourth Era
        int month = 7;    // 0 = Morning Star .. 11 = Evening Star
        int day = 17;     // 1-based
    };

    inline constexpr int kMonthDays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

    // the date a_days game days passed, given that a_nowDays is a_now
    Date At(double a_days, const Date& a_now, double a_nowDays);

    // the month's name, a catalogue key ("Frostfall")
    std::string_view MonthKey(int a_month);

    // "17th of Frostfall" (English), "17 Soufflegivre", "17. Eisherbst"... in the language
    std::string Words(const Date& a_date, std::string_view a_language);
}
