#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

// The game's own thread (DKS-16, the suite's PUMP-RULE.md): the thread the game's frame update runs on, as the suite's
// game-thread pump sees it (third_party/dovah-api/DovahGameThread.h, DovahHub's pump when DovahHub 0.97.4+ is there).
// Every event, timer and DovahHub message that leads to a DovahHub read, or to Keepsakes' own tables, goes through Run.
namespace keepsakes::gamethread
{
    // kPostLoad: nothing since DHUB-217 (DovahHub's own pump runs Keepsakes' work; there is no second one)
    void Install();

    // the calling thread is the game thread (the frame update's, as the pump saw it)
    bool On();

    // capture before starting background work; check again on the game thread before using its result
    std::uint32_t SaveGeneration();

    // run now when on the game thread, else at the next frame, from the pump. Work handed in off the game thread is
    // logged once per kind. Dropped if another save starts loading before it runs.
    void Run(std::string a_what, std::function<void()> a_run);

    // a DovahHub read's answer, passed through: an empty one (DovahHub refuses its reads off the game thread with "") is
    // logged with the thread it came on, so a refusal is never silent
    std::string_view Read(std::string_view a_call, const char* a_answer);

    // two frames later (the 3D attached, DovahDamage told of the death), on the game thread. Dropped if another save
    // starts loading meanwhile.
    void Later(std::string a_what, std::function<void()> a_run);

    // a_delay from now, on the game thread (DKS-52). It belongs to the save loaded when it was handed in: dropped if
    // another save starts loading before it runs, however long the wait
    void After(std::chrono::milliseconds a_delay, std::string a_what, std::function<void()> a_run);

    // kPreLoadGame and kNewGame: jobs of the last save that haven't run yet never will (SAVE-LEAK)
    void Forget();

    // kPostLoadGame and kNewGame: the game thread is logged once
    void AtLoad();
}
