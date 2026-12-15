#pragma once

// DHUB-205, DHUB-283: the two game versions DovahHub runs on. It is an AE-only build, for Skyrim SE/AE 1.6.1170 (the
// player's decision of 5 Dec 2026) and Steam's 1.7.104 (DHUB-283, 15 Dec). SKSEPlugin_Load asks this before
// SKSE::Init, which loads the address library and ends the game with a message box when there is none for it. On
// any other version DovahHub writes one line to its log and stays off. No game or CommonLib headers, so the native
// test can include it.
#include <cstdint>
#include <string>

namespace DovahHub::RuntimeGate
{
    constexpr bool Supported(std::uint16_t a_major, std::uint16_t a_minor, std::uint16_t a_patch) noexcept
    {
        return a_major == 1 && ((a_minor == 6 && a_patch == 1170) || (a_minor == 7 && a_patch == 104));
    }

    inline std::string UnsupportedLine(std::uint16_t a_major, std::uint16_t a_minor, std::uint16_t a_patch, std::uint16_t a_build)
    {
        return "DovahHub does not run on Skyrim " + std::to_string(a_major) + '.' + std::to_string(a_minor) + '.' +
               std::to_string(a_patch) + '.' + std::to_string(a_build) +
               ". It runs on Skyrim SE/AE 1.6.1170 and 1.7.104 only, so it stays off this session.";
    }
}
