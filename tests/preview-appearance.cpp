#include "PreviewAppearance.h"
#undef NDEBUG
#include <cassert>
#include <iostream>
#include <map>

int main()
{
    using DovahHub::PreviewAppearance;
    const PreviewAppearance original{1, 0x14, 7, 100, 200, 0xE0C080, {10, 11}, {300, 400}};
    std::map<PreviewAppearance, int> retained{{original, 1}};
    assert(retained.at(original) == 1);
    auto changed = original;
    const auto add = [&] {
        assert(!retained.contains(changed));
        retained.emplace(changed, 2);
        assert(retained.at(original) == 1);
    };
    changed.save++; add();
    changed = original; changed.actor++; add();
    changed = original; changed.outfit++; add();
    changed = original; changed.root++; add();
    changed = original; changed.face++; add();
    changed = original; changed.headParts[1]++; add();
    changed = original; changed.hairColour++; add();
    changed = original; changed.meshes[0]++; add();
    changed = original; changed.meshes[1]++; add();
    assert(retained.size() == 10);
    std::cout << "PASS preview appearance: stable reuse, save/outfit/face/hair/mesh changes keep separate retained entries\n";
}
