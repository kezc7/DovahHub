#pragma once
// DHUB-195: the Now snapshot for browsers (src/NowImpl.cpp). Game thread.
#include <functional>

#include "third_party/nlohmann/json.hpp"

namespace DovahHub::NowImpl
{
    using Json = nlohmann::json;
    // Filled in at load: the quick actions (DHUB-102) and the modules' "now" sections (DHUB-103).
    extern std::function<Json()> g_quickActions;
    extern std::function<Json(bool)> g_moduleSections;
    Json Build(RE::PlayerCharacter* a_player);
    // From the wardrobe poll: builds and publishes while a browser is connected.
    void Tick();
    Json ModuleSections(bool);
    // A save change: the last snapshot goes.
    void Reset();
}
