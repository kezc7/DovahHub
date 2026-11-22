#pragma once
// DHUB-191: the edge where another party calls into DovahHub (SKSE's messages and co-save callbacks, an input sink,
// DovahMenu, DovahWheel, Chronicle, a Papyrus reply, a worker thread). An exception that leaves DovahHub there ends the
// game, so each such entry runs its body through Run, which catches it, logs where, and carries on.
//
//   SKSE calls OnCosaveSave(intfc)  ->  Boundary::Run("co-save save", [&]() { SaveCosave(intfc); });
//
// The logger is set once at load (SetLog), so this header has no game or log types and tests/boundary.cpp checks it.
#include <exception>
#include <utility>

namespace DovahHub::Boundary
{
    using LogFn = void (*)(const char* a_where, const char* a_what) noexcept;

    inline LogFn& LogHook()
    {
        static LogFn hook = nullptr;
        return hook;
    }

    inline void SetLog(LogFn a_log) { LogHook() = a_log; }

    // True when the body finished; false when it threw (logged, never rethrown).
    template <class F>
    bool Run(const char* a_where, F&& a_body) noexcept
    {
        try {
            std::forward<F>(a_body)();
            return true;
        } catch (const std::exception& e) {
            if (auto* log = LogHook()) log(a_where, e.what());
        } catch (...) {
            if (auto* log = LogHook()) log(a_where, nullptr);
        }
        return false;
    }

    // The same for a body that returns a value: a_failed when it threw.
    template <class R, class F>
    R Value(const char* a_where, R a_failed, F&& a_body) noexcept
    {
        try {
            return std::forward<F>(a_body)();
        } catch (const std::exception& e) {
            if (auto* log = LogHook()) log(a_where, e.what());
        } catch (...) {
            if (auto* log = LogHook()) log(a_where, nullptr);
        }
        return a_failed;
    }
}
