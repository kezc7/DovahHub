#pragma once
// DHUB-195: the Magic tab: spell actions, cached descriptions and the spell refresh (src/Magic.cpp).
#include <string>
#include "host/HostView.h"

namespace DovahHub::Magic
{
    // Drops the brackets the game puts round numbers in composed descriptions ("<25>%" -> "25%").
    std::string StripNumberTags(const std::string& text);
    // A form's description, built from its effects when it has none, cached per form until a save loads.
    std::string DescriptionOf(RE::TESDescription* description, RE::TESForm* form);
    // At kPostLoadGame and kNewGame.
    void ClearDescriptionCache();
    // Sends the Magic tab's rows (spells, powers, shouts and active effects) to the page (game thread).
    void RefreshSpells(Host::View::ViewHandle view);
}
