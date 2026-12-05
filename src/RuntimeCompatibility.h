#pragma once

#include "plugin.h"

#include <SKSE/SKSE.h>

namespace Plugin::RuntimeCompatibility
{
    constexpr SKSE::PluginVersionData MakePluginVersionData()
    {
        SKSE::PluginVersionData version{};
        version.PluginVersion(Plugin::VERSION);
        version.PluginName(Plugin::NAME);
        version.AuthorName("KezC7");
        // DHUB-205: exactly 1.6.1170, with no version-independence bits and no "uses no structs" claim (DovahHub reads
        // the game's structures throughout), so SKSE itself declines to load it on another runtime.
        version.CompatibleVersions({ SKSE::RUNTIME_SSE_1_6_1170 });
        return version;
    }
}
