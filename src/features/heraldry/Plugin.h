#pragma once

// DHUB-215: what DovahHeraldry's own pch.h brought in beside CommonLib, for the feature's files inside DovahHub (whose
// pch.h is src/pch.h). Each of them includes this after "pch.h".
#include <spdlog/sinks/basic_file_sink.h>

#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/PathText.h"  // DHR-74

using namespace std::literals;

namespace dovah::port
{
    // DHUB-215: the game's corner notification (Debug.Notification). CommonLibSSE-NG 8b032fa has no RE::DebugNotification;
    // this is the call b93280e's made (SE 52050, AE 52933), as DovahMenu's port does (src/features/menu/Hub.cpp). Game
    // thread.
    inline void DebugNotification(const char* a_text, const char* a_sound = nullptr, bool a_cancelIfQueued = true)
    {
        using Fn = void(const char*, const char*, bool);
        static REL::Relocation<Fn> notification{ RELOCATION_ID(52050, 52933) };
        notification(a_text, a_sound, a_cancelIfQueued);
    }
}
