// cl /std:c++20 /utf-8 /EHsc /Isrc tests/ui-text.cpp
// DHUB-56: Ui() returns the English words native always sent, and keeps the template and parts so the
// page can show the text from its catalogue; TakeScript hands them over once, bounded.
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "UiText.h"
#include <iostream>
using namespace DovahHub;
int main()
{
    UiText::TakeScript();
    const std::string name = "Iron Dagger";
    CHECK(Ui("Made {0} ({1}).", name, 3) == "Made Iron Dagger (3).");
    CHECK(Ui("Equipped {0}.", "Steel Sword") == "Equipped Steel Sword.");
    CHECK(Ui("Slot {0} added.", std::size_t{ 4 }) == "Slot 4 added.");
    CHECK(Ui("Wig on.") == "Wig on.");
    // A part that looks like a field is kept as it is; a missing part leaves the field.
    CHECK(Ui("{0} and {1}", "{1}", "B") == "{1} and B");
    CHECK(UiText::Fill("{0} and {2}", { "A" }) == "A and {2}");
    const auto script = UiText::TakeScript();
    CHECK(script.starts_with("window.DovahHubI18n&&DovahHubI18n.learn(") && script.ends_with(");"));
    constexpr std::size_t head = std::string_view("window.DovahHubI18n&&DovahHubI18n.learn(").size();
    const auto list = nlohmann::json::parse(script.substr(head, script.size() - head - 2));
    CHECK(list.size() == 5);
    CHECK(list[0]["s"] == "Made Iron Dagger (3)." && list[0]["t"] == "Made {0} ({1})." && list[0]["a"] == nlohmann::json({ "Iron Dagger", "3" }));
    CHECK(list[3]["t"] == "Wig on." && list[3]["a"].empty());
    // Taken once: nothing is sent twice.
    CHECK(UiText::TakeScript().empty());
    // Bounded while no page takes them: the newest are kept.
    {
        for (int i = 0; i < 600; ++i) Ui("Slot {0} added.", i);
        const std::lock_guard lock{ UiText::mutex };
        CHECK(UiText::pending.size() == UiText::kMaxPending && UiText::pending.back().text == "Slot 599 added." && UiText::pending.front().text == "Slot 88 added.");
    }
    std::cout << "PASS ui-text: English kept, template and parts recorded, handed over once, bounded\n";
    // DHUB-57: a story export catches how every line was made, on its own thread, and the page's queue
    // is left alone; the capture ends with its scope.
    {
        const auto queued = [] { const std::lock_guard lock{ UiText::mutex }; return UiText::pending.size(); }();
        std::vector<UiText::Entry> built;
        {
            const UiText::Capture capture{ built };
            CHECK(Ui("I travelled on, discovering {0}.", Ui("{0} and {1}", "Riverwood", "Helgen")) == "I travelled on, discovering Riverwood and Helgen.");
        }
        CHECK(built.size() == 2 && built[0].templ == "{0} and {1}" && built[1].parts[0] == "Riverwood and Helgen");
        CHECK([] { const std::lock_guard lock{ UiText::mutex }; return UiText::pending.size(); }() == queued);
        Ui("Wig on.");
        CHECK(built.size() == 2);
        std::cout << "PASS ui-text: an export captures how its lines were made without touching the page's queue\n";
    }
}
