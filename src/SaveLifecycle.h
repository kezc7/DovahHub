#pragma once
// DHUB-192: what each part of DovahHub does when a save changes, in one place. SKSE tells DovahHub four things:
//
//   PreLoad   a save is about to load (kPreLoadGame); the last save's state must go
//   Revert    the co-save is reverted before a load or a new game (may come on another thread)
//   PostLoad  a save finished loading (kPostLoadGame)
//   NewGame   a new game began (kNewGame); no PreLoad comes before it
//
// Each part adds its steps with the phase and an order within that phase. Run(phase) runs that phase's steps by order
// (each through Boundary, so one that throws is logged and the rest still run). The orders are explicit because the
// phases don't share one order: before a load the wardrobe originals go back before the page caches are cleared, and
// after it the caches are cleared first.
//
// The save epoch counts save changes. Work queued for one save checks it with ForSave and is dropped if another save
// has begun since. No game types here, so tests/save-lifecycle.cpp checks it.
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "Boundary.h"

namespace DovahHub::SaveLifecycle
{
    // The host callback ABI carries only text. Keep the original epoch on the dispatching
    // thread while it parses that text and queues a second job, even if SKSE reverts concurrently.
    class PageCall
    {
    public:
        explicit PageCall(std::uint64_t a_epoch) : previous_(std::exchange(origin_, a_epoch)) {}
        PageCall(const PageCall&) = delete;
        PageCall& operator=(const PageCall&) = delete;
        ~PageCall() { origin_ = previous_; }
        static std::uint64_t Origin() { return origin_; }

    private:
        static inline thread_local std::uint64_t origin_ = 0;
        std::uint64_t previous_;
    };

    enum class Phase : std::uint8_t { PreLoad, Revert, PostLoad, NewGame };

    inline const char* PhaseName(Phase a_phase)
    {
        switch (a_phase) {
        case Phase::PreLoad: return "kPreLoadGame";
        case Phase::Revert: return "the co-save revert";
        case Phase::PostLoad: return "kPostLoadGame";
        case Phase::NewGame: return "kNewGame";
        }
        return "?";
    }

    struct Step
    {
        std::string part;   // "wardrobe", "bestiary", ...: what the step belongs to
        std::string what;   // what it does, for the log
        Phase phase;
        int order;
        std::function<void()> run;
    };

    class Registry
    {
    public:
        // False (and not added) when the phase already has a step at that order, so two steps can't race for a place.
        bool Add(std::string a_part, std::string a_what, Phase a_phase, int a_order, std::function<void()> a_run)
        {
            const std::lock_guard lock{ mutex_ };
            for (const auto& step : steps_) {
                if (step.phase == a_phase && step.order == a_order) return false;
            }
            steps_.push_back({ std::move(a_part), std::move(a_what), a_phase, a_order, std::move(a_run) });
            return true;
        }

        // Runs the phase's steps by order. Returns how many threw (each logged through Boundary).
        int Run(Phase a_phase)
        {
            if (a_phase == Phase::PreLoad || a_phase == Phase::NewGame) changing_ = true;
            // Copied under the lock and run outside it, so a step may queue work or read the registry.
            std::vector<Step> steps;
            {
                const std::lock_guard lock{ mutex_ };
                for (const auto& step : steps_) {
                    if (step.phase == a_phase) steps.push_back(step);
                }
            }
            std::sort(steps.begin(), steps.end(), [](const Step& a, const Step& b) { return a.order < b.order; });
            int failed = 0;
            for (const auto& step : steps) {
                if (!step.run) continue;
                if (!Boundary::Run(step.what.c_str(), step.run)) ++failed;
            }
            if (a_phase == Phase::PostLoad || a_phase == Phase::NewGame) changing_ = false;
            return failed;
        }

        // The phase's steps in run order, as "part: what" (the log at load and the tests).
        std::vector<std::string> Plan(Phase a_phase) const
        {
            std::vector<std::pair<int, std::string>> plan;
            {
                const std::lock_guard lock{ mutex_ };
                for (const auto& step : steps_) {
                    if (step.phase == a_phase) plan.emplace_back(step.order, step.part + ": " + step.what);
                }
            }
            std::sort(plan.begin(), plan.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            std::vector<std::string> out;
            for (auto& entry : plan) out.push_back(std::move(entry.second));
            return out;
        }

        bool Has(const std::string& a_part, Phase a_phase) const
        {
            const std::lock_guard lock{ mutex_ };
            return std::any_of(steps_.begin(), steps_.end(), [&](const Step& s) { return s.part == a_part && s.phase == a_phase; });
        }

        std::size_t Size() const
        {
            const std::lock_guard lock{ mutex_ };
            return steps_.size();
        }

        void Clear()  // tests
        {
            const std::lock_guard lock{ mutex_ };
            steps_.clear();
        }

        // The save epoch: bumped by a step in PreLoad, Revert and NewGame (as the character generation always was).
        std::atomic<std::uint64_t>& Epoch() { return epoch_; }

        // Capture before the first host handoff. Zero stays invalid even after loading finishes.
        // Main-menu settings can run outside a transition without a loaded character.
        std::uint64_t PageEpoch() const
        {
            const auto epoch = epoch_.load();
            return changing_.load() ? 0 : epoch;
        }

        std::uint64_t OriginEpoch() const
        {
            const auto origin = PageCall::Origin();
            return origin ? origin : epoch_.load();
        }

        bool AcceptPage(std::uint64_t a_epoch) const { return a_epoch && a_epoch == PageEpoch(); }

        // Wraps work queued for the save that's current now: when it runs after another save has begun, it does nothing.
        std::function<void()> ForSave(std::function<void()> a_work)
        {
            return [this, epoch = epoch_.load(), work = std::move(a_work)]() {
                if (epoch_.load() == epoch && work) work();
            };
        }

        // DHUB-206: as ForSave, but work that finds another save begun runs a_stale instead, so a caller waiting on an
        // answer gets one. The epoch is read when this is called (when the request arrives), on the same counter the
        // PreLoad, Revert and NewGame steps bump, so a load in between always counts as a change.
        std::function<void()> ForSaveOr(std::function<void()> a_work, std::function<void()> a_stale)
        {
            return [this, epoch = OriginEpoch(), work = std::move(a_work), stale = std::move(a_stale)]() {
                if (epoch_.load() == epoch) {
                    if (work) work();
                } else if (stale) {
                    stale();
                }
            };
        }

    private:
        mutable std::mutex mutex_;
        std::vector<Step> steps_;
        std::atomic<bool> changing_{ false };
        std::atomic<std::uint64_t> epoch_{ 1 };
    };

    // DovahHub's one registry: never destroyed, as SKSE never unloads the plugin and callbacks may outlive statics.
    inline Registry& Lifecycle()
    {
        static Registry* registry = new Registry();
        return *registry;
    }
}
