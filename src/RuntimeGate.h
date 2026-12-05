#pragma once

// DHUB-205: the one game version DovahHub runs on (the player's decision of 5 Dec 2026). It is an AE-only build,
// for Skyrim SE/AE 1.6.1170. SKSEPlugin_Load asks this before SKSE::Init, which loads the address library and ends
// the game with a message box when there is none for it. On any other version, Steam's 1.7.104 included, DovahHub
// writes one line to its log and stays off. No game or CommonLib headers, so the native test can include it.
#include <cstdint>
#include <string>

namespace DovahHub::RuntimeGate
{
    constexpr bool Supported(std::uint16_t a_major, std::uint16_t a_minor, std::uint16_t a_patch) noexcept
    {
        return a_major == 1 && a_minor == 6 && a_patch == 1170;
    }

    inline std::string UnsupportedLine(std::uint16_t a_major, std::uint16_t a_minor, std::uint16_t a_patch, std::uint16_t a_build)
    {
        return "DovahHub does not run on Skyrim " + std::to_string(a_major) + '.' + std::to_string(a_minor) + '.' +
               std::to_string(a_patch) + '.' + std::to_string(a_build) +
               ". It runs on Skyrim SE/AE 1.6.1170 only, so it stays off this session.";
    }
}
