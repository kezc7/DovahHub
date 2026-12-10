#pragma once

// Keepsakes' commands in Chronicle's input bar (when Chronicle is installed), for marking poster spots and for testing:
//   /keepsakes.poster.mark [hold]   the wall under the crosshair becomes a poster spot (PosterSpots-marked.json)
//   /keepsakes posters              every spot and what it shows
//   /keepsakes bounty <gold>        adds bounty in the hold you're in (non-violent), to see posters go up
//   /keepsakes update               brings every place near you up to date now
//   /keepsakes selftest             the in-game self-test (DKS-23, src/plugin/SelfTest.h), on a save you can throw away
// Replies go to Chronicle's "keepsakes" channel and the log. They are for testers, in English.
namespace keepsakes::commands
{
    // kDataLoaded (or later: Chronicle may load after us)
    void Install();
}
