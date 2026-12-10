#pragma once

#include <cstdint>
#include <functional>
#include <vector>

// What every playthrough starts from (SAVE-LEAK): before a save loads and on a new game, every feature forgets what it
// knew; after the load, the "loaded" listeners run once. SKSE calls its load callback only when the save has a co-save
// with our records, so the listeners are run from the game's own "loaded" and "new game" messages instead: a save made
// before Keepsakes, or a new game, starts clean and ready too. Pure; the plugin's Saves.cpp calls it.
namespace keepsakes::savecycle
{
    class Cycle
    {
    public:
        // what each feature forgets (its co-save tables and anything it keeps in memory about the playthrough)
        void OnForget(std::function<void()> a_forget) { _forget.push_back(std::move(a_forget)); }
        // run once per save loaded or new game started, after the co-save was read
        void OnReady(std::function<void()> a_ready) { _ready.push_back(std::move(a_ready)); }

        // SKSE's revert, the game's "loading a save" message, or a new game: everything forgotten, not ready
        void Forget();
        // SKSE's load callback read our records for this save
        void CoSaveRead() { _coSaveRead = true; }
        // the game's "save loaded" message: the listeners run once when the load worked
        void Loaded(bool a_ok);
        // the game's "new game" message: forgotten, then ready
        void NewGame();
        // the records were put back as they were (the self-test, DKS-23): the listeners run again, so each feature matches
        // its records to the world once more. Nothing when no save is ready.
        void Again();

        bool Ready() const { return _isReady; }
        // the last load had our records (false: a save without Keepsakes data, or a new game)
        bool HadCoSave() const { return _hadCoSave; }
        // the playthrough began with a new game, not a load (nothing of it can come from another mod's saved data yet)
        bool IsNewGame() const { return _newGame; }
        std::uint32_t ReadyCount() const { return _readyCount; }

    private:
        void RunReady();

        std::vector<std::function<void()>> _forget;
        std::vector<std::function<void()>> _ready;
        bool                               _coSaveRead = false;
        bool                               _hadCoSave = false;
        bool                               _isReady = false;
        bool                               _newGame = false;
        std::uint32_t                      _readyCount = 0;
    };
}
