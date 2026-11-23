#pragma once
// DHUB-195: the game's clock and dates as its menus word them (src/GameClock.cpp). Game thread.
#include <cstdint>
#include <string>

namespace DovahHub::GameClock
{
    // "3:07 PM"; "" for a bad hour.
    std::string FormatGameClock(float hour);
    // A string game setting, or a_fallback when it is missing or empty.
    std::string GameSettingString(const char* name, const char* fallback);
    // "Sundas, 17th of Last Seed", from the calendar now, a_days ago, or the fields themselves.
    std::string FormatGameDate(const RE::Calendar& calendar);
    std::string FormatGameDateOfDays(const RE::Calendar& calendar, double a_days);
    std::string FormatGameDateFields(std::uint32_t a_dayOfWeek, std::uint32_t a_month, int a_day);
}
