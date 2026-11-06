// cl /std:c++20 /utf-8 /EHsc /Isrc tests/ui-text.cpp
// DHUB-56: Ui() returns the English words native always sent, and keeps the template and parts so the
// page can show the text from its catalogue; TakeScript hands them over once, bounded.
#include "UiText.h"
#include <cassert>
#include <iostream>
using namespace DovahHub;
int main()
{
    UiText::TakeScript();
    const std::string name = "Iron Dagger";
    assert(Ui("Made {0} ({1}).", name, 3) == "Made Iron Dagger (3).");
    assert(Ui("Equipped {0}.", "Steel Sword") == "Equipped Steel Sword.");
    assert(Ui("Slot {0} added.", std::size_t{ 4 }) == "Slot 4 added.");
    assert(Ui("Wig on.") == "Wig on.");
    // A part that looks like a field is kept as it is; a missing part leaves the field.
    assert(Ui("{0} and {1}", "{1}", "B") == "{1} and B");
    assert(UiText::Fill("{0} and {2}", { "A" }) == "A and {2}");
    const auto script = UiText::TakeScript();
    assert(script.starts_with("window.DovahHubI18n&&DovahHubI18n.learn(") && script.ends_with(");"));
    constexpr std::size_t head = std::string_view("window.DovahHubI18n&&DovahHubI18n.learn(").size();
    const auto list = nlohmann::json::parse(script.substr(head, script.size() - head - 2));
    assert(list.size() == 5);
    assert(list[0]["s"] == "Made Iron Dagger (3)." && list[0]["t"] == "Made {0} ({1})." && list[0]["a"] == nlohmann::json({ "Iron Dagger", "3" }));
    assert(list[3]["t"] == "Wig on." && list[3]["a"].empty());
    // Taken once: nothing is sent twice.
    assert(UiText::TakeScript().empty());
    // Bounded while no page takes them: the newest are kept.
    {
        for (int i = 0; i < 600; ++i) Ui("Slot {0} added.", i);
        const std::lock_guard lock{ UiText::mutex };
        assert(UiText::pending.size() == UiText::kMaxPending && UiText::pending.back().text == "Slot 599 added." && UiText::pending.front().text == "Slot 88 added.");
    }
    std::cout << "PASS ui-text: English kept, template and parts recorded, handed over once, bounded\n";
    // DHUB-57: a story export catches how every line was made, on its own thread, and the page's queue
    // is left alone; the capture ends with its scope.
    {
        const auto queued = [] { const std::lock_guard lock{ UiText::mutex }; return UiText::pending.size(); }();
        std::vector<UiText::Entry> built;
        {
            const UiText::Capture capture{ built };
            assert(Ui("I travelled on, discovering {0}.", Ui("{0} and {1}", "Riverwood", "Helgen")) == "I travelled on, discovering Riverwood and Helgen.");
        }
        assert(built.size() == 2 && built[0].templ == "{0} and {1}" && built[1].parts[0] == "Riverwood and Helgen");
        assert([] { const std::lock_guard lock{ UiText::mutex }; return UiText::pending.size(); }() == queued);
        Ui("Wig on.");
        assert(built.size() == 2);
        std::cout << "PASS ui-text: an export captures how its lines were made without touching the page's queue\n";
    }
}
