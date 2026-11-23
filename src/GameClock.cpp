#include "pch.h"
#include "GameClock.h"

// DHUB-195: moved from main.cpp's sections as they were, into a translation unit of its own.
// The game's clock and dates as its menus word them (the game settings for day and month names).
namespace DovahHub::GameClock
{
    // In-game clock and date from RE::Calendar, shared by the bottom-bar
    // player summary and the Loot history so both word them the same way.
    std::string FormatGameClock(float hour)
    {
        if (!std::isfinite(hour) || hour < 0.0f) {
            return {};
        }
        const auto totalMinutes = static_cast<int>(hour * 60.0f) % (24 * 60);
        const int hours24 = totalMinutes / 60;
        const int minutes = totalMinutes % 60;
        const int hours12 = hours24 % 12 == 0 ? 12 : hours24 % 12;
        char buffer[16]{};
        std::snprintf(buffer, sizeof(buffer), "%d:%02d %s", hours12, minutes, hours24 < 12 ? "AM" : "PM");
        return buffer;
    }

    // The game's localised GMST string, or the fallback. Checked on purpose: CommonLib's
    // Calendar::GetMonthName and GetOrdinalSuffix dereference the same lookups unchecked.
    std::string GameSettingString(const char* name, const char* fallback)
    {
        auto* gmst = RE::GameSettingCollection::GetSingleton();
        auto* setting = gmst ? gmst->GetSetting(name) : nullptr;
        if (setting && setting->GetType() == RE::Setting::Type::kString) {
            if (const char* value = setting->GetString(); value && value[0] != '\0') {
                return value;
            }
        }
        return fallback;
    }

    std::string FormatGameDateFields(std::uint32_t a_dayOfWeek, std::uint32_t a_month, int a_day);

    // e.g. "Morndas, 17th of Last Seed". Day of week follows RE::Calendar's
    // own rule (whole days passed, mod 7, Sundas first).
    std::string FormatGameDate(const RE::Calendar& calendar)
    {
        return FormatGameDateFields(calendar.GetDayOfWeek() % 7, calendar.GetMonth() % 12, static_cast<int>(calendar.GetDay()));
    }

    // The date a_days (days passed, as the calendar counts them) fell on: counted back from today,
    // with the game's month lengths.
    std::string FormatGameDateOfDays(const RE::Calendar& calendar, double a_days)
    {
        static constexpr int kMonthDays[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        const auto back = static_cast<int>(std::floor(calendar.GetDaysPassed()) - std::floor(a_days));
        int month = static_cast<int>(calendar.GetMonth() % 12);
        int day = static_cast<int>(calendar.GetDay());
        for (int i = 0; i < back && i < 400 * 365; ++i) {
            if (--day < 1) {
                month = (month + 11) % 12;
                day = kMonthDays[month];
            }
        }
        const int dayOfWeek = ((static_cast<int>(calendar.GetDayOfWeek() % 7) - back) % 7 + 7) % 7;
        return FormatGameDateFields(static_cast<std::uint32_t>(dayOfWeek), static_cast<std::uint32_t>(month), day);
    }

    std::string FormatGameDateFields(std::uint32_t a_dayOfWeek, std::uint32_t a_month, int a_day)
    {
        static constexpr const char* kDays[7][2] = {
            { "sDaySunday", "Sundas" }, { "sDayMonday", "Morndas" }, { "sDayTuesday", "Tirdas" },
            { "sDayWednesday", "Middas" }, { "sDayThursday", "Turdas" }, { "sDayFriday", "Fredas" },
            { "sDaySaturday", "Loredas" }
        };
        static constexpr const char* kMonths[12][2] = {
            { "sMonthJanuary", "Morning Star" }, { "sMonthFebruary", "Sun's Dawn" }, { "sMonthMarch", "First Seed" },
            { "sMonthApril", "Rain's Hand" }, { "sMonthMay", "Second Seed" }, { "sMonthJune", "Midyear" },
            { "sMonthJuly", "Sun's Height" }, { "sMonthAugust", "Last Seed" }, { "sMonthSeptember", "Hearthfire" },
            { "sMonthOctober", "Frostfall" }, { "sMonthNovember", "Sun's Dusk" }, { "sMonthDecember", "Evening Star" }
        };

        const auto dayOfWeek = a_dayOfWeek % 7;
        const auto month = a_month % 12;
        const int day = a_day;
        const char* suffixSetting = "sDefaultOrdSuffix";
        const char* suffixFallback = "th";
        if (day == 1 || day == 21 || day == 31) {
            suffixSetting = "sFirstOrdSuffix";
            suffixFallback = "st";
        } else if (day == 2 || day == 22) {
            suffixSetting = "sSecondOrdSuffix";
            suffixFallback = "nd";
        } else if (day == 3 || day == 23) {
            suffixSetting = "sThirdOrdSuffix";
            suffixFallback = "rd";
        }

        return GameSettingString(kDays[dayOfWeek][0], kDays[dayOfWeek][1]) + ", " + std::to_string(day) +
               GameSettingString(suffixSetting, suffixFallback) + " of " +
               GameSettingString(kMonths[month][0], kMonths[month][1]);
    }
}
