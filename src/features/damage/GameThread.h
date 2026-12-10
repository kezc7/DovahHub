#pragma once

#include "core/TaskGate.h"

#include <cstdint>
#include <functional>

// The game thread is the thread the game's frame update runs on, as the suite's pump sees it
// (DovahHub's, or DovahGameThread.h's own hook without DovahHub). SKSE's AddTask and AddUITask can
// both run on worker threads in some load orders, so game work is posted to the pump instead.
// Without a pump (the hook couldn't be installed), RE::Main's threadID stands in.
namespace dovah::game_thread
{
    // at kPostLoad, once every plugin is loaded
    void Install();
    // true while a frame hook runs the posted work
    [[nodiscard]] bool Pumping() noexcept;
    // the game thread, 0 before the pump has seen a frame
    [[nodiscard]] std::uint32_t Id() noexcept;
    [[nodiscard]] std::uint32_t Current() noexcept;
    [[nodiscard]] bool OnIt() noexcept;

    // Logs once per place that game work there ran on another thread. place is a string literal.
    void WarnOff(const char* place) noexcept;

    // Runs work now on the game thread, or posts it to the pump's next frame. With a gate, only one
    // posted at a time: a caller asking every frame can't pile them up.
    void Run(const char* place, std::function<void()> work, core::TaskGate* gate = nullptr);

    // Any thread, the game thread included: work runs on the game thread at the next frame, never now.
    // For work that steps once a frame (the overlay's frame, the self-test). Safe to call from the work itself,
    // with or without a frame hook.
    void Next(const char* place, std::function<void()> work);
}
