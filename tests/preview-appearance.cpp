#include "PreviewAppearance.h"
#include <cstdlib>
#include <iostream>
#include <map>
#include <string>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

int main()
{
    using DovahHub::PreviewAppearance;
    // Two loads of the same person: the scene is new each time, but the key is only made of
    // stable identities, so the second finds the first copy.
    const auto keyFor = [](const std::vector<std::string>& meshes) {
        PreviewAppearance key{ 0x14, 7, 0x13746, true, 5000, 1000, 0xC0A080, 0xE0C080, { 10, 11 }, { 250, -100, 3 }, 0 };
        key.models = DovahHub::kAppearanceHashSeed;
        for (const auto& mesh : meshes) key.models = DovahHub::HashAppearanceText(key.models, mesh);
        return key;
    };
    const auto original = keyFor({ "FemaleHead", "textures/actors/character/female/femalehead.dds", "Hair", "textures/hair/a.dds" });
    std::map<PreviewAppearance, int> retained{ { original, 1 } };
    CHECK(retained.contains(keyFor({ "FemaleHead", "textures/actors/character/female/femalehead.dds", "Hair", "textures/hair/a.dds" })));
    // Piece boundaries count: moving text between two pieces is another look.
    CHECK(keyFor({ "ab", "c" }) != keyFor({ "a", "bc" }));

    auto changed = original;
    const auto add = [&] {
        CHECK(!retained.contains(changed));
        retained.emplace(changed, 2);
        CHECK(retained.at(original) == 1);
    };
    changed.actor++; add();
    changed = original; changed.outfit++; add();
    changed = original; changed.race++; add();
    changed = original; changed.female = false; add();
    changed = original; changed.weight++; add();
    changed = original; changed.height++; add();
    changed = original; changed.skinTone++; add();
    changed = original; changed.hairColour++; add();
    changed = original; changed.headParts[1]++; add();
    changed = original; changed.face[0]++; add();
    changed = keyFor({ "FemaleHead", "textures/actors/character/female/femalehead.dds", "Hair", "textures/hair/b.dds" }); add();
    CHECK(retained.size() == 12);
    std::cout << "PASS preview appearance: the same look reuses its copy; outfit/race/body/face/hair/mesh changes keep separate copies\n";

    // At most kPreviewCopiesPerPerson copies per person, counted apart for each person.
    DovahHub::PreviewCopyBudget budget;
    for (int i = 0; i < DovahHub::kPreviewCopiesPerPerson; ++i) {
        CHECK(!budget.Full(0x14));
        budget.Add(0x14);
    }
    CHECK(budget.Full(0x14) && budget.Made(0x14) == DovahHub::kPreviewCopiesPerPerson);
    CHECK(!budget.Full(0xA2C94) && budget.Made(0xA2C94) == 0);
    std::cout << "PASS preview copies: bounded per person\n";
}
