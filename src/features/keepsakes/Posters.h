#pragma once

#include <optional>
#include <string>

#include "core/PosterArt.h"

// Wanted posters in the game (DKS-7, DKS-8). When a hold's tier is reached, the poster is drawn: the player's face from
// DovahHub's saved portrait (or an ink silhouette when DovahHub has none, logged), the heading, the description, the
// epithet and the reward, kept in the co-save (record PSTA) and made into the texture "poster:<hold>".
namespace keepsakes::posters
{
    // SKSEPlugin_Load: the co-save record; kDataLoaded: the listeners
    void Register();
    void Install();

    // game thread
    const poster::Art*         ArtFor(std::string_view a_hold);
    std::optional<std::string> Texture(std::string_view a_hold);  // the poster's texture once it is drawn
    // the texture worker's fonts for a language (only the worker draws, so they need no lock): the posters', and the
    // portraits' and charters' (DKS-62, DKS-63)
    const poster::Fonts& WorkerFonts(const std::string& a_language);
    // DKS-56: a poster whose weathering has gone up a step since it was drawn is drawn again (gates::kPosterWeathering)
    void Age();

    // the epithet key the story allows now ("" for none), the description key for the player
    std::string Epithet();
    std::string Description();
}
