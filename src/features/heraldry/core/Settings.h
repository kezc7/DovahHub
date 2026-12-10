#pragma once

#include <string>
#include <string_view>

#include "core/heraldry/Render.h"

// DovahHeraldry.ini: the player's settings, shown in DovahHub's Settings tab.
namespace dovah
{
    struct Settings
    {
        static constexpr std::string_view kFollow = "follow";

        std::string language{ kFollow };  // "follow" (DovahHub's language) or a language code
        std::string lastHubLanguage;       // the last language DovahHub told us, for "follow" (DHUB-58)
        bool        rule = true;           // follow the rule of tincture: the Herald tab won't offer what breaks it (DHR-13)
        heraldry::Finish finish = heraldry::Finish::EnamelPaint;  // how the arms are painted (DHR-26)
        bool        homeBanners = true;    // hang the shown design in each home the player owns (DHR-32)
        bool        unlocks = false;       // DHR-20: some parts are earned in play; off, everything is open from the start
        bool        selfTest = false;      // DHR-47: [Debug] bSelfTest=1 runs the self-test once, after the first save loaded

        // The language to show: the chosen one, or with "follow" the last one DovahHub sent, or English until it has
        // sent one. DovahHub's page language isn't a supported module API yet, so nothing else is guessed.
        std::string Effective() const;

        // [General] sLanguage=follow / sLastHubLanguage=de / bRuleOfTincture=1 / sFinish=enamelPaint / bHomeBanners=1 / bUnlocks=0, and [Debug] bSelfTest=0. Unknown keys and bad values are ignored, so an old or
        // hand-edited file still loads.
        static Settings    FromIni(std::string_view a_text);
        std::string        ToIni() const;
    };
}
