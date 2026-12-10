// DMN-30: did the mod's menu open? The comparison of the menus before and after a launch, and the watch.
#include "features/menu/core/OpenCheck.h"

#include <cstdio>

int RunOpenCheckTests()
{
    namespace OC = DovahMenu::Core::OpenCheck;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        if (!ok) {
            ++failures;
            std::printf("FAIL opencheck: %s\n", label);
        }
    };
    using Step = OC::Watch::Step;

    // DovahMenu has just closed: its Magelight focus menu is still there for a moment (DMN-28).
    const std::vector<std::string> before{ "HUD Menu", "Cursor Menu", "MagelightFocus" };
    check(OC::NewMenu(before, { { "HUD Menu", "MagelightFocus" }, false }).empty(), "DovahMenu's own lingering focus menu is not the mod's");
    check(OC::NewMenu({ "HUD Menu" }, { { "HUD Menu", "MagelightFocus" }, false }).empty(), "a Magelight focus menu alone never counts");
    check(OC::NewMenu(before, { { "HUD Menu", "PrismaUI_FocusMenu" }, false }) == "PrismaUI_FocusMenu", "a PrismaUI page's focus menu counts");
    check(OC::NewMenu(before, { { "HUD Menu", "Journal Menu" }, false }) == "Journal Menu", "a game menu counts");
    check(OC::NewMenu({ "HUD Menu", "Journal Menu" }, { { "HUD Menu", "Journal Menu" }, false }).empty(),
          "a menu already open before the launch is not the mod's");
    check(OC::NewMenu(before, { { "HUD Menu", "MagelightFocus" }, true }) == OC::kMagelightPage, "another mod's Magelight page holding UI mode counts");
    check(OC::NewMenu(before, { { "Fader Menu", "LoadWaitSpinner", "HUD Menu" }, false }).empty(), "fades and spinners are not the mod's menu");

    OC::Watch watch(3000);
    watch.Begin(before);
    check(watch.Tick({ before, false }, 25) == Step::Waiting, "nothing yet: it waits");
    check(watch.Tick({ { "HUD Menu" }, false }, 900) == Step::Waiting, "DovahMenu's focus menu going away is not an open");
    check(watch.Tick({ { "HUD Menu", "PrismaUI_FocusMenu" }, false }, 1140) == Step::Opened, "the mod's menu coming up ends the watch");
    check(watch.Opened() == "PrismaUI_FocusMenu" && watch.Ms() == 1140, "it names the menu and when it came");

    watch.Begin({ "HUD Menu" });
    check(watch.Opened().empty(), "Begin starts a fresh watch");
    check(watch.Tick({ { "HUD Menu" }, false }, 2975) == Step::Waiting, "still waiting just before the limit");
    check(watch.Tick({ { "HUD Menu" }, false }, 3000) == Step::Missing, "the DMN-28 case: nothing in 3 s is a didn't-open");
    check(watch.LimitMs() == 3000, "the limit is 3 s");

    // A callback can open its menu inside the launch: the menus before are taken before it, so it still counts.
    watch.Begin({ "HUD Menu" });
    check(watch.Tick({ { "HUD Menu", "Journal Menu" }, false }, 0) == Step::Opened, "a menu that opened inside the launch counts at once");

    check(OC::Notice("{name} didn't open.", "MiniPets") == "MiniPets didn't open.", "the notice names the mod");
    check(OC::Notice("{name} が開きませんでした。", "MiniPets") == "MiniPets が開きませんでした。", "the notice keeps the translation around the name");
    check(OC::Notice("no placeholder", "MiniPets") == "no placeholder", "a text without {name} is left alone");
    return failures;
}
