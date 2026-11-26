#pragma once
// DHUB-195: the Now snapshot for browsers (src/NowImpl.cpp). Game thread.
#include <functional>

#include "third_party/nlohmann/json.hpp"

namespace DovahHub::NowImpl
{
    using Json = nlohmann::json;
    // Filled in at load: the quick actions (DHUB-102).
    extern std::function<Json()> g_quickActions;
    Json Build(RE::PlayerCharacter* a_player);
    // From the wardrobe poll: builds and publishes while a browser is connected.
    void Tick();
    // A save change: the last snapshot goes.
    void Reset();
}
