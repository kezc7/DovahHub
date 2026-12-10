#include "Location.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace dovah::core
{
    namespace
    {
        [[nodiscard]] bool Contains(std::string_view haystack, std::string_view needle) noexcept
        {
            return std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(), [](char a, char b) {
                       return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
                   }) != haystack.end();
        }
    }

    BodyPart ClassifyBodyPart(std::string_view nodeName) noexcept
    {
        // only humanoid "NPC ..." bones are reliable
        if (!Contains(nodeName, "NPC ")) return BodyPart::Unknown;
        if (Contains(nodeName, "Head") || Contains(nodeName, "Neck")) return BodyPart::Head;
        if (Contains(nodeName, "UpperArm") || Contains(nodeName, "Forearm") || Contains(nodeName, "Hand") ||
            Contains(nodeName, "Finger")) {
            return BodyPart::Arm;
        }
        if (Contains(nodeName, "Thigh") || Contains(nodeName, "Calf") || Contains(nodeName, "Foot") ||
            Contains(nodeName, "Toe")) {
            return BodyPart::Leg;
        }
        // NPC Root sits between the feet, leave it unknown
        if (Contains(nodeName, "Spine") || Contains(nodeName, "Pelvis") || Contains(nodeName, "Clavicle")) {
            return BodyPart::Torso;
        }
        return BodyPart::Unknown;
    }

    void ImpactTable::Record(std::uint32_t target, std::uint32_t shooter, BodyPart part, TimePoint when) noexcept
    {
        auto& slot = _records[_next++ % _records.size()];
        slot = Record_{ target, shooter, part, when, true };
    }

    BodyPart ImpactTable::Take(std::uint32_t target, std::uint32_t attacker, TimePoint now,
                               std::chrono::milliseconds window) noexcept
    {
        Record_* best = nullptr;
        for (auto& record : _records) {
            if (!record.valid) continue;
            // another thread can stamp it a tick after now
            const auto age = now > record.when ? now - record.when : TimePoint::duration::zero();
            if (age > window) {
                record.valid = false;
                continue;
            }
            if (record.target != target || record.shooter != attacker) continue;
            if (!best || record.when > best->when) best = &record;
        }
        if (!best) return BodyPart::Unknown;
        best->valid = false;
        return best->part;
    }

    void ImpactTable::Clear() noexcept
    {
        for (auto& record : _records) record.valid = false;
        _next = 0;
    }
}
