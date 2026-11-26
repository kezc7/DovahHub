#pragma once
// DHUB-195: The freeze probes (the player's extra-data lock read raw and watched, and the lock tracer), in src/FreezeProbes.cpp.
#include <cstdint>
#include <optional>

namespace DovahHub::FreezeProbes
{
    struct ExtraLockState
    {
        std::uint32_t writerThread;
        std::uint32_t readers;
        bool writeLocked;
    };

    // The player's extra-data lock's two words, read raw; nullopt with no player or extra list.
    std::optional<ExtraLockState> ReadPlayerExtraLock();
    // [Debug] LockTracer=true in DovahHub.ini: hooks the lock's read path to trace who takes it.
    void InstallLockTracer();
    // A thread that samples the lock and reports one held too long.
    void StartPlayerLockWatch();
    // Logs the lock's state after a_step (only when a reader is held, if a_onlyIfHeld).
    void LogPlayerExtraLock(const char* a_step, bool a_onlyIfHeld = false);
}
