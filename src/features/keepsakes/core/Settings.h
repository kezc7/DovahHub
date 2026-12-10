#pragma once

#include <cstdint>
#include <string>
#include <string_view>

// DovahHubKeepsakes.ini: the player's settings, shown in DovahHub's Settings (the Keepsakes tab's cog).
namespace keepsakes
{
    struct Settings
    {
        static constexpr std::string_view kFollow = "follow";

        // Each feature has its own switch (the add-on is one install, three features)
        bool posters = true;
        bool trophies = true;
        bool letters = true;

        // Wanted posters: the bounty in a hold that puts up each tier (a murder always means "Wanted for murder")
        std::uint32_t posterWanted = 1000;       // "Wanted"
        std::uint32_t posterDeadOrAlive = 3000;  // "Wanted, dead or alive"

        // Letters: at most this many arrive per game day and per game week
        std::uint32_t lettersPerDay = 1;
        std::uint32_t lettersPerWeek = 3;
        // the stablemaster's extended warranty letter (DKS-17): once a playthrough, or after every horse bought
        bool warrantyEveryHorse = false;

        // [Debug] the in-game self-test (DKS-23) runs once, ten seconds after the first save loads; for testers, on a
        // save they can throw away. Not shown in DovahHub's Settings.
        bool selfTest = false;

        std::string language{ kFollow };  // "follow" (DovahHub's language) or a language code
        std::string lastHubLanguage;       // the last language DovahHub told us, for "follow"

        // The language to show: the chosen one, or with "follow" the last one DovahHub sent, or English until then.
        std::string Effective() const;

        // Keeps every value in range (the tiers ascending, the week's letters at least the day's)
        void Clamp();

        // [General] / [Posters] / [Letters] keys as ToIni writes them. Unknown keys and bad values are ignored, so an
        // old or hand-edited file still loads.
        static Settings FromIni(std::string_view a_text);
        std::string     ToIni() const;
    };

    // The suite's language codes: en, fr, de, it, es, pl, tr, zh-CN, ja, ko. Older stored values (zh-Hans, English
    // names) map to their code; anything else gives "".
    std::string_view LanguageCode(std::string_view a_value);
    inline bool      IsLanguage(std::string_view a_value) { return !a_value.empty() && LanguageCode(a_value) == a_value; }
}
