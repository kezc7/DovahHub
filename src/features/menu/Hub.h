#pragma once
// DovahMenu's panel: a Magelight page listing the mods it can open, opened by one key or the pad combo.

#include "api/DovahMenu_API.h"
#include "features/menu/core/Catalog.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

namespace DovahMenu::Hub
{
    // SKSE kDataLoaded: acquire Magelight, create the page, bind the key. Without Magelight the panel is
    // absent but the registry API still works.
    void Init();

    // Rescan Data\Magelight and Data\PrismaUI\views and merge with the registry. Game thread (or kDataLoaded): it
    // reads the game's data handler and INI settings.
    // a_why names the occasion in the timing line (DMN-56).
    void Rebuild(const char* a_why);

    // The registry changed: refresh the page at the next frame if it is showing. Any thread; call it with no
    // registry lock held.
    void CatalogChanged();

    // Bind a new key in place of the current one, live. On failure the old key stays bound and a_error
    // (when given) says why. Without a page there is nothing to bind and it returns true.
    bool Rebind(std::uint32_t a_scancode, std::string* a_error = nullptr);
    void Refresh();  // rescan and resend the page its state (after a setting or language change)
    void Tick();
    bool Busy();  // a launch is waiting for DovahMenu's UI mode to be released

    // A save loaded or a new game began (a_why: "a save load", ...): the page starts again at the top.
    void GameLoaded(const char* a_why);

    // A key or button went down (a_pad: on the controller). The page shows that device's prompts. Any thread.
    void NoteInput(bool a_pad);

    // The id of whoever opens with a_chord ("DovahMenu" for its own key), "" for nobody or for text that is
    // not a key. Rescans first, so registrations made since the last open count.
    std::string KeyOwner(std::string_view a_chord);

    bool IsOpen();
    bool Available();

    // ---- for the self-test (DMN-29), game thread ----
    bool PageReady();         // the page has loaded and said it is ready
    bool OwnsUIMode();        // DovahMenu holds Magelight's UI mode
    bool OtherOwnsUIMode();   // another mod's Magelight page holds it
    std::vector<DovahMenu::Core::Entry> Listed();  // what the list shows now
    // DMN-35, for the self-test: as if the player chose a hotkey on a_code from the Hotkeys section (DovahMenu
    // must be open): DovahMenu closes, and the key goes to the game once nothing is in front of it. a_done(sent,
    // detail) once the key-up went out, or with why not. False when DovahMenu isn't open or is busy.
    bool PressKeyForTest(std::uint32_t a_code, std::function<void(bool, std::string)> a_done);
    // DMN-34: built-in route entries that aren't listed, with why (Devotion isn't installed, ...).
    std::vector<std::pair<std::string, std::string>> RouteAbsences();
    // How a launch ended (DMN-30): the launcher's answer, then whether a menu came up.
    struct LaunchOutcome
    {
        bool accepted = false;  // the callback ran, the key went, or Magelight showed the page
        std::string code;       // "launch.accepted", "launch.relay", "error.timeout", ...
        std::string opened;     // the menu that came up, "" for none (always "" for a HUD view)
        int openedMs = -1;      // after the launcher's answer
        int waitedMs = 0;       // how long DovahMenu watched for it
        std::string why;        // DMN-36: why it failed, as DovahHub.log says it ("" when it didn't)
    };

    // Opens a_id as if it were picked on the page (DovahMenu must be open): DovahMenu closes and the launch
    // runs. a_done gets the outcome, once the menu came up or the watch gave up, instead of the notice or
    // the failed-launch reopen. False when it can't start.
    bool LaunchForTest(const std::string& a_id, std::function<void(LaunchOutcome)> a_done);
    void DropLaunchObserver();
    DOVAHMENU_API::Result Open();
    DOVAHMENU_API::Result Close();
}
