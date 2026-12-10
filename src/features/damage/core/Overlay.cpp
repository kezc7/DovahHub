#include "core/Overlay.h"

#include <cmath>
#include <format>

namespace dovah::core::overlay
{
    void Plan(const Snapshot& snapshot, Drawn& drawn, Actions& actions) noexcept
    {
        actions.count = 0;
        const auto add = [&actions](Step step, std::size_t slot) { actions.list[actions.count++] = { step, slot }; };
        for (std::size_t slot = 0; slot < kSlots; ++slot) {
            const auto& number = snapshot.numbers[slot];
            if (number.serial == 0) {
                if (drawn.serial[slot] != 0) add(Step::Remove, slot);
                drawn.serial[slot] = 0;
                continue;
            }
            // the movie's createNumber reuses a slot's field, so a new number needs no remove first
            if (drawn.serial[slot] != number.serial) add(Step::Create, slot);
            drawn.serial[slot] = number.serial;
            add(number.visible ? Step::Place : Step::Hide, slot);
        }
        if (snapshot.marker.visible) {
            add(Step::ShowMarker, 0);
        } else if (drawn.marker) {
            add(Step::HideMarker, 0);
        }
        drawn.marker = snapshot.marker.visible;
        if (snapshot.readout.visible) {
            add(Step::ShowReadout, 0);
        } else if (drawn.readout) {
            add(Step::HideReadout, 0);
        }
        drawn.readout = snapshot.readout.visible;
    }

    std::string ReadoutValue(double dps)
    {
        return std::format("{}", static_cast<long long>(std::llround((std::max)(0.0, dps))));
    }

    std::string ReadoutDetail(double dealt, float seconds)
    {
        const auto whole = static_cast<long long>((std::max)(0.0F, seconds));
        return std::format("{} / {}:{:02}", static_cast<long long>(std::llround((std::max)(0.0, dealt))), whole / 60, whole % 60);
    }
}
