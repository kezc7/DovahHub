#pragma once

#include <RE/Skyrim.h>
#include <REL/Relocation.h>
#include <SKSE/SKSE.h>

#include <cstdint>
#include <string_view>

namespace logger = SKSE::log;

// A person's name as the game shows it: the reference's own (mods name generated children and
// renamed followers there), else the base record's.
inline const char* PersonName(RE::TESObjectREFR* a_ref)
{
    const char* name = a_ref ? a_ref->GetDisplayFullName() : nullptr;
    return name && *name ? name : (a_ref ? a_ref->GetName() : nullptr);
}

#define DLLEXPORT __declspec(dllexport)
