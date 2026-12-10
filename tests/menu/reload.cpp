// DMN-42: Magelight loads the page again after releasing it for video memory. The plugin tells a reload from the
// first load, and the message line comes back on a page loaded again while the menu is open.
#include "features/menu/core/PageLoads.h"

#include <cstdio>

int RunPageReloadTests()
{
    using namespace DovahMenu::Core;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        if (!ok) {
            ++failures;
            std::printf("FAIL reload: %s\n", label);
        }
    };

    // As the 20 Nov playthrough log has it: loaded at 11:35, released at 11:53, loaded again at 11:57 and at 12:10.
    PageLoads loads;
    check(loads.Reloads() == 0 && loads.Loads() == 0, "nothing loaded yet");
    check(!loads.Loaded(), "the first load is not a reload");
    check(loads.Reloads() == 0, "no reload after the first load");
    check(loads.Loaded() && loads.Reloads() == 1, "the 11:57 load is reload 1");
    check(loads.Loaded() && loads.Reloads() == 2 && loads.Loads() == 3, "the 12:10 load is reload 2 of 3 loads");

    // A launch failed: the message is set, then the menu opens again.
    PageMessage message;
    check(message.Take().key.empty(), "no message before any is set");
    message.Set("error.notOpened", "Devotion");
    const auto first = message.Take();
    check(first.key == "error.notOpened" && first.name == "Devotion", "the opening push sends the message and its name");
    // Magelight released the page as the menu opened: the page loaded again gets the same message.
    const auto again = message.Take();
    check(again.key == "error.notOpened" && again.name == "Devotion", "a page loaded again while open shows the message again");
    check(message.Take().key == "error.notOpened", "every push while open keeps it (hiding a row doesn't clear it)");
    message.Closed();
    check(message.Take().key.empty(), "closed: a page loaded while the menu is shut shows no message");

    // UIModeExited calls Closed before RunPending sets the next opening's message; if a message is set before a
    // close instead, the close still leaves it for that opening.
    message.Set("error.launch");
    message.Closed();
    check(message.Take().key == "error.launch", "a message set for the next opening survives a close that comes after it");
    message.Set("error.hotkey");
    check(message.Take().key == "error.hotkey", "a newer message replaces the shown one");
    message.Set("error.launch");
    message.Clear();
    check(message.Take().key.empty(), "a game load clears the shown and the next message");

    // DMN-53: a failed launch set its message, but DovahMenu couldn't open again (another mod held Magelight's UI
    // mode). The next, unrelated opening shows nothing old.
    message.Set("error.notOpened", "Devotion");
    message.Withdraw();
    check(message.Take().key.empty(), "a message whose opening didn't happen is not shown at a later one");
    message.Set("error.hotkey");
    check(message.Take().key == "error.hotkey", "shown while open");
    message.Set("error.launch");
    message.Withdraw();
    check(message.Take().key == "error.hotkey", "withdrawing a new message keeps the one on screen");
    message.Closed();
    message.Withdraw();
    check(message.Take().key.empty(), "a close through either path, then a refused opening: nothing is left");

    return failures;
}
