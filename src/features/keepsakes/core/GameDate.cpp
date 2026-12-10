#include "core/GameDate.h"

#include <algorithm>
#include <cmath>

#include "core/Localization.h"
#include "core/Settings.h"

namespace keepsakes::gamedate
{
    Date At(double a_days, const Date& a_now, double a_nowDays)
    {
        // whole days between, counted on the calendar from today. DKS-52: a broken value (a damaged co-save) is today,
        // whole years go at once (the calendar's years are all 365 days), and the month is always one of the twelve
        const double between = std::floor(a_days) - std::floor(a_nowDays);
        Date         d = a_now;
        d.month = (d.month % 12 + 12) % 12;
        d.day = std::clamp(d.day, 1, kMonthDays[d.month]);
        if (!std::isfinite(between) || std::fabs(between) > 365.0 * 100000) return d;
        auto delta = static_cast<long long>(between);
        d.year += static_cast<int>(delta / 365);
        delta %= 365;
        while (delta > 0) {
            if (++d.day > kMonthDays[d.month]) {
                d.day = 1;
                if (++d.month == 12) d.month = 0, ++d.year;
            }
            --delta;
        }
        while (delta < 0) {
            if (--d.day < 1) {
                if (--d.month < 0) d.month = 11, --d.year;
                d.day = kMonthDays[d.month];
            }
            ++delta;
        }
        return d;
    }

    std::string_view MonthKey(int a_month)
    {
        // the game's own English names (its spelling: Heartfire, Mid Year)
        static constexpr std::string_view kMonths[12] = { "Morning Star", "Sun's Dawn", "First Seed", "Rain's Hand", "Second Seed", "Mid Year",
            "Sun's Height", "Last Seed", "Heartfire", "Frostfall", "Sun's Dusk", "Evening Star" };
        return kMonths[(a_month % 12 + 12) % 12];
    }

    std::string Words(const Date& a_date, std::string_view a_language)
    {
        std::string day = std::to_string(a_date.day);
        if (a_language == "en" || !IsLanguage(a_language)) {
            const int  n = a_date.day;
            const auto suffix = (n % 100 >= 11 && n % 100 <= 13) ? "th" : n % 10 == 1 ? "st" : n % 10 == 2 ? "nd" : n % 10 == 3 ? "rd" : "th";
            day += suffix;
        }
        return Format("{0} of {1}#date", a_language, { day, Translate(MonthKey(a_date.month), a_language) });
    }
}
