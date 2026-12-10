#include "core/SaveCycle.h"

namespace keepsakes::savecycle
{
    void Cycle::Forget()
    {
        // twice in a load (the game's "loading" message, then SKSE's revert), both before the records are read
        for (const auto& forget : _forget) forget();
        _isReady = false;
        _coSaveRead = false;
    }

    void Cycle::Loaded(bool a_ok)
    {
        _hadCoSave = _coSaveRead;
        _coSaveRead = false;
        _newGame = false;
        if (a_ok) RunReady();
    }

    void Cycle::NewGame()
    {
        Forget();
        _hadCoSave = false;
        _newGame = true;
        RunReady();
    }

    void Cycle::Again()
    {
        if (_isReady) RunReady();
    }

    void Cycle::RunReady()
    {
        _isReady = true;
        ++_readyCount;
        for (const auto& ready : _ready) ready();
    }
}
