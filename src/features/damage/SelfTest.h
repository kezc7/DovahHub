#pragma once

#include "core/Model.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace RE
{
    class Actor;
    class GFxMovieView;
}

// The in-game self-test (DDA-14). It runs only when asked: bSelfTest = true in DovahDamage.ini (or the
// Settings page) runs it once after the next save loads, and DovahHub's Diagnostics > Run self-test runs it
// when DovahHub serves the self-test calls. It spawns a skeever in front of the player, made no one's enemy so
// it starts no fight (DDA-21), hits it with each
// damage kind and counts hits against the numbers the overlay drew, logs the threads the overlay's updates
// arrived on, measures each label font's characters off screen, reads the test back through the stats API,
// opens and closes the Settings page in DovahHub, and cleans up: any fight on the skeever ended, then a wait of at
// most 10 s for the player and the followers to be out of combat. Lines go to DovahDamage.log as
//   SELFTEST DovahDamage <step> PASS|FAIL|SKIP <detail>
// and to DovahHub when DovahHub started it. The steps and their verdicts are in core/SelfTest.h.
namespace dovah::selftest
{
    // kPostLoadGame and kNewGame: runs the test if bSelfTest asked for one
    void OnGameLoaded();
    // DovahHub's start callback, on the game thread
    void StartFromHub(const char* runJson);
    [[nodiscard]] bool Running() noexcept;

    // The page's answer to {"selfTest":"settings"} reports sections, rows and controls.
    [[nodiscard]] std::string OnPageReport(const char* json);

    // What the run watches. Each is one relaxed load when no run is on.
    // The game's health-damage call, before anything decides whether to show it.
    void NoteHit(const RE::Actor* target, const RE::Actor* attacker) noexcept;
    // a damage number for the target went into the overlay's queue, coloured as type. A damage step counts only
    // the player's (attacker), since anything near the skeever may hit it too.
    void NoteQueued(const RE::Actor* target, const RE::Actor* attacker, core::DamageType type) noexcept;
    // a healing number for the target went into the overlay's queue, coloured as type: the heal step counts only
    // these (DDA-20)
    void NoteHealing(const RE::Actor* target, core::DamageType type) noexcept;
    // The render path's three (any thread; atomics and the movie only, no lock, no log):
    // the overlay told the movie to draw a number for target (a FormID) in field `index`; reads it back
    void NoteDrawn(std::uint32_t target, RE::GFxMovieView* movie, std::size_t index, std::string_view text) noexcept;
    // the overlay menu's AdvanceMovie, wherever it ran
    void NoteOverlayUpdate(bool onGameThread, std::uint32_t thread) noexcept;
    // the overlay drew a frame: counts it and does the run's font probe when the run has asked for it
    void OnRender(RE::GFxMovieView* movie) noexcept;
}
