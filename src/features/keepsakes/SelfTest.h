#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "core/SelfTest.h"

// The in-game self-test (DKS-23, the suite's SELFTEST-CARDS.md). It runs only when started, on a save you can throw
// away: Chronicle's /keepsakes selftest, DovahHubKeepsakes.ini [Debug] bSelfTest=1 (once, ten seconds after the first
// save loads in a session), or DovahHub's Settings > Diagnostics > Run self-test when DovahHub serves it (0.98.0).
//
// The steps are core/SelfTest.h's kSteps, each run through the feature's own code on the game thread (the pump), each
// checked by reading the game afterwards. Every line goes to DovahHubKeepsakes.log, and to DovahHub when it started the
// run. Before the first step every Keepsakes record is copied; the last step takes away everything the run made (the
// trophy, mount and plaque, the poster, the test person, the letter books) and puts the records back.
namespace keepsakes::selftest
{
    // kDataLoaded, after hub::Install: DovahHub's runner (when it has one) and the INI flag
    void Install();

    // game thread: a run begins. a_by names who started it; a_done, when given, hears the DONE line. False, with a_why,
    // when one is already going or no game is loaded.
    bool Start(std::string_view a_by, std::string& a_why, std::function<void(const std::string&)> a_done = {});

    // any thread: a run is going. The features keep quiet meanwhile: no story events or Library entries for what the
    // run makes, and the letters' timer sends nothing.
    bool Running();
}
