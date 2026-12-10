#pragma once

#include <string>

// The world noticing your keepsakes (DKS-25, core/Notice.h has the rules): every few seconds, a person near one of
// your mounted trophies may turn to look at it and remark on it (or on your arms on its plaque), and a guard who sees
// you in a hold where your poster is up may say they know your face. The head turn is the game's own
// Actor.SetLookAt; the words are a corner notice ("Ysolda: ..."), in the shown language.
namespace keepsakes::notice
{
    // kDataLoaded: the timer and the save listeners
    void Install();

    // the self-test: a_person remarks on the nearest mounted trophy now, whatever the cooldowns. The words said, or
    // why nothing was ("" never).
    std::string RemarkNowForTest(RE::FormID a_person, bool& a_said);
}
