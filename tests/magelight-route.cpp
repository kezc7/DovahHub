// DHUB-214 (merge cut 2): DovahHub's one Magelight mod has two views that take UI mode, its page and the list of mod
// menus. host/MagelightRoute.h decides which side each event is for, and which side has just lost the mode.
#include "host/MagelightRoute.h"

#include <cstdio>
#include <cstdlib>

namespace
{
    int g_failed = 0;
    void Check(bool a_ok, const char* a_what)
    {
        if (!a_ok) {
            ++g_failed;
            std::printf("FAIL magelight route: %s\n", a_what);
        }
    }
}

int main()
{
    using namespace Host::View::Route;
    constexpr std::uint64_t page = 7, list = 9;

    {
        State s;  // the list is off: everything is the page's, as before the merge
        const auto entered = Decide(s, Kind::Entered, page);
        Check(entered.toPage && !entered.toList && !entered.pageLost && !entered.listLost, "no list: the page's entry");
        Check(Decide(s, Kind::Exited, 0).toPage, "no list: the page's exit");
        Check(Decide(s, Kind::Refused, 0).toPage && !Decide(s, Kind::Everyone, 0).toList, "no list: refusals and RenderDead are the page's");
    }
    {
        State s;
        s.list = list;
        s.asked = list;
        auto step = Decide(s, Kind::Entered, list);
        Check(step.toList && !step.toPage && !step.pageLost, "the list opens");
        Check(s.mode == list, "and holds the mode");
        step = Decide(s, Kind::Exited, 0);
        Check(step.toList && !step.toPage && s.mode == 0, "its exit is the list's");

        s.asked = page;
        step = Decide(s, Kind::Entered, page);
        Check(step.toPage && !step.toList && !step.listLost, "the page opens");
        step = Decide(s, Kind::Exited, 0);
        Check(step.toPage && !step.toList, "its exit is the page's");
    }
    {
        State s;
        s.list = list;
        Decide(s, Kind::Entered, page);
        auto step = Decide(s, Kind::Entered, list);  // "switched": the page's mode went to the list in place
        Check(step.toList && step.pageLost && !step.toPage, "switched to the list: the page is told it lost the mode");
        step = Decide(s, Kind::Entered, page);
        Check(step.toPage && step.listLost && !step.toList, "switched back: the list is told it closed");
    }
    {
        State s;
        s.list = list;
        s.asked = list;
        Check(Decide(s, Kind::Refused, 0).toList, "a refusal goes to the view that asked last: the list");
        s.asked = page;
        Check(Decide(s, Kind::Refused, 0).toPage, "or the page");
        Check(Decide(s, Kind::ViewEvent, list).toList && !Decide(s, Kind::ViewEvent, list).toPage, "the list's DOM ready is the list's");
        Check(Decide(s, Kind::ViewEvent, page).toPage, "the page's is the page's");
        const auto dead = Decide(s, Kind::Everyone, 0);
        Check(dead.toPage && dead.toList, "RenderDead reaches both");
        Check(Decide(s, Kind::Other, 0).toPage, "the mod's own events stay the page's");
    }

    if (g_failed) {
        return EXIT_FAILURE;
    }
    std::printf("PASS magelight route: two views of one mod, each told its own UI-mode events\n");
    return EXIT_SUCCESS;
}
