#pragma once

#include <exception>

namespace dovah::core
{
    // A failed diagnostic must not turn a handled exception into a second failure.
    template <class Work, class Report>
    [[nodiscard]] bool RunGuarded(Work&& work, Report&& report) noexcept
    {
        try {
            try {
                work();
                return true;
            } catch (const std::exception& error) {
                report(&error);
            } catch (...) {
                report(nullptr);
            }
        } catch (...) {
        }
        return false;
    }
}
