// DHUB-139: a page the UI host loads again is told apart from its first load (src/PageLoads.h).
#include "PageLoads.h"

#include <cstdio>
#include <cstdlib>
#include <string>

static int g_failed = 0;
static void Check(bool a_ok, const char* a_what)
{
    if (!a_ok) {
        std::printf("FAIL %s\n", a_what);
        ++g_failed;
    }
}

int main()
{
    using namespace DovahHub::PageLoads;
    Counter loads;
    Check(loads.Loads(3) == 0 && loads.Reloads() == 0, "nothing loaded yet");
    Check(!loads.Loaded(3), "the first load is not a load again");
    Check(loads.Loaded(3), "the second load of the same view is");
    Check(loads.Loaded(3), "and every load after it");
    Check(loads.Loads(3) == 3 && loads.Reloads() == 2, "three loads, two of them again");
    Check(!loads.Loaded(7), "another view's first load is its own");
    Check(loads.Reloads() == 2, "a first load adds no reload");
    loads.Forget(3);
    Check(!loads.Loaded(3), "a view made again starts from its first load");
    Check(loads.Reloads() == 2, "the session's count stays");

    Check(AgainLine(3, 1, false, "") ==
              "DovahHub: the page for view 3 loaded again (1 this session); DovahHub is closed, so it gets the first-load calls and stays hidden",
          "closed: first-load calls only");
    Check(AgainLine(3, 2, true, "") ==
              "DovahHub: the page for view 3 loaded again (2 this session); DovahHub is open, so it gets the first-load calls and the open again",
          "open: and the open again");
    Check(AgainLine(3, 4, true, "container") ==
              "DovahHub: the page for view 3 loaded again (4 this session); DovahHub is open for the container screen, so it gets the first-load calls and that open again",
          "open for a screen: that screen again");

    if (g_failed) {
        std::printf("%d page-loads check(s) failed\n", g_failed);
        return EXIT_FAILURE;
    }
    std::printf("PASS page loads: a page loaded again is told apart from its first load, per view, and logged with what it's sent\n");
    return EXIT_SUCCESS;
}
