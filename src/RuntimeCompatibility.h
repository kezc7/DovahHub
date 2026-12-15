#pragma once

#include "plugin.h"

#include <SKSE/SKSE.h>

namespace Plugin::RuntimeCompatibility
{
    // DHUB-283: CommonLib names no 1.7.104 constant. SKSE 2.3.1 compares the packed number with its own
    // RUNTIME_VERSION_1_7_104 (0x01070680), as it does 1.6.1170's with RUNTIME_VERSION_1_6_1170 (0x01064920).
    inline constexpr REL::Version RUNTIME_SSE_1_7_104{ 1, 7, 104, 0 };
    static_assert(RUNTIME_SSE_1_7_104.pack() == 0x01070680);
    static_assert(SKSE::RUNTIME_SSE_1_6_1170.pack() == 0x01064920);

    constexpr SKSE::PluginVersionData MakePluginVersionData()
    {
        SKSE::PluginVersionData version{};
        version.PluginVersion(Plugin::VERSION);
        version.PluginName(Plugin::NAME);
        version.AuthorName("KezC7");
        // DHUB-205, DHUB-283: exactly 1.6.1170 and 1.7.104, with no version-independence bits and no "uses no structs"
        // claim (DovahHub reads the game's structures throughout), so SKSE itself declines to load it on any other
        // runtime. CommonLib (8b032fa) reads 1.7.104's format-5 Address Library and knows the 1.7.99 layouts.
        version.CompatibleVersions({ SKSE::RUNTIME_SSE_1_6_1170, RUNTIME_SSE_1_7_104 });
        return version;
    }
}
