#pragma once
// DovahHubKeepsakes_API.h — DovahHub Keepsakes (wanted posters, trophies, letters) for other SKSE plugins.
// Header-only, no import library: DovahHubKeepsakes.dll, or DovahHub.dll with Keepsakes built in (DovahHub 0.99.39), is
// reached by GetModuleHandle/GetProcAddress, so a mod that includes this still loads when Keepsakes is not installed
// (RequestApi returns nullptr).
//
//   #include "DovahHubKeepsakes_API.h"
//
//   if (const auto* ks = DOVAHKEEPSAKES_API::RequestApi()) {
//       if (ks->IsFeatureOn("letters")) { /* ... */ }
//   }
//
// Same loader pattern and version rules as the rest of the suite (DovahHub_API.h). Later versions append to the
// table; check hostVersionNumber before using anything appended.
//
// C++17. Depends only on <windows.h> (for the loader; define DOVAHKEEPSAKES_API_NO_LOADER to drop it) and the
// standard library.

#include <cstdint>

#ifndef DOVAHKEEPSAKES_API_NO_LOADER
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <windows.h>
#endif

namespace DOVAHKEEPSAKES_API
{
    inline constexpr std::uint32_t kApiVersion1 = 1;

    struct DovahKeepsakesApi1
    {
        std::uint32_t apiVersion;         // = kApiVersion1
        const char*   hostVersion;        // "0.1.0"
        std::uint32_t hostVersionNumber;  // MAJOR*10000 + MINOR*100 + PATCH

        // Any thread. Whether a feature is switched on in the player's settings: "posters", "trophies" or "letters".
        // False for any other name.
        bool (*IsFeatureOn)(const char* feature);
    };

    inline std::uint32_t PackVersion(std::uint32_t major, std::uint32_t minor, std::uint32_t patch)
    {
        return major * 10000 + minor * 100 + patch;
    }

#ifndef DOVAHKEEPSAKES_API_NO_LOADER
    // nullptr when Keepsakes is not installed (on its own, or in DovahHub and turned on) or does not serve this version.
    // The old DLL first, then DovahHub.dll.
    inline const DovahKeepsakesApi1* RequestApi()
    {
        using RequestFn = const void* (*)(std::uint32_t);
        for (const wchar_t* name : { L"DovahHubKeepsakes.dll", L"DovahHub.dll" }) {
            const HMODULE mod = GetModuleHandleW(name);
            if (!mod) continue;
            const auto request = reinterpret_cast<RequestFn>(GetProcAddress(mod, "DovahHubKeepsakes_RequestApi"));
            if (const void* api = request ? request(kApiVersion1) : nullptr) return static_cast<const DovahKeepsakesApi1*>(api);
        }
        return nullptr;
    }
#endif
}
