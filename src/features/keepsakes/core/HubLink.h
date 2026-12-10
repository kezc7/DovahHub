#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// Keepsakes without DovahHub (DKS-30; the suite's rule "two Hub add-ons", 16 Nov). Keepsakes is a DovahHub add-on: its
// tab, its settings screen and the page's actions (writing a letter, mounting a trophy) live in
// DovahHub. Without DovahHub it still loads and keeps what needs no screen: posters go up and come down, letters
// arrive and open as notes, trophies are earned, and what was placed before stays. It says once, in its log and in
// the game, which parts need DovahHub. Pure: the plugin's Hub.cpp finds DovahHub and shows the words.
namespace keepsakes::hublink
{
    // what DovahHub_API's RequestApi and RegisterModule gave
    struct Link
    {
        bool          found = false;       // DovahHub.dll answered
        bool          registered = false;  // and took the Keepsakes module
        std::uint32_t version = 0;         // its hostVersionNumber (9900 for 0.99.0), when found
    };

    // the tab and every page action can be used
    bool Available(const Link& a_link);

    // The log line at load when they can't: why, what still works and what needs DovahHub. Empty when available.
    std::string AbsentLog(const Link& a_link);

    // The one-time message in the game, a catalogue key (Translations.inc), shown once a session after the first
    // save loads when the tab can't be used.
    inline constexpr std::string_view kAbsentNotice =
        "DovahHub Keepsakes can't reach DovahHub, so its tab, writing letters and mounting trophies are off. Wanted posters and the letters you're sent still work.";

    // Each time something the player did would open the Keepsakes tab (a keepsake poster read, a trophy activated):
    // a catalogue key, so nothing happens silently.
    inline constexpr std::string_view kOpensInHub = "This keepsake opens in DovahHub, and DovahHub isn't running.";

    // true the first time it's asked, never again
    class Once
    {
    public:
        bool Take();

    private:
        bool _taken = false;
    };
}
