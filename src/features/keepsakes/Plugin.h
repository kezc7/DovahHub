#pragma once

// DHUB-217: what DovahHub Keepsakes' own pch.h brought in beside CommonLib, for the feature's files inside DovahHub (whose
// pch.h is src/pch.h). Each of them includes this after "pch.h".
#include <spdlog/sinks/basic_file_sink.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// DovahHub's pch.h brings in windows.h without NOMINMAX; DovahHub Keepsakes was built with it, and its std::min and
// std::max calls would meet windows.h's macros
#ifdef min
#    undef min
#endif
#ifdef max
#    undef max
#endif

using namespace std::literals;

namespace keepsakes::port
{
    // DHUB-217: the game's corner notification (Debug.Notification). CommonLibSSE-NG 8b032fa has no RE::DebugNotification;
    // this is the call b93280e's made (SE 52050, AE 52933), as Heraldry's port does (src/features/heraldry/Plugin.h). Game
    // thread.
    inline void DebugNotification(const char* a_text, const char* a_sound = nullptr, bool a_cancelIfQueued = true)
    {
        using Fn = void(const char*, const char*, bool);
        static REL::Relocation<Fn> notification{ RELOCATION_ID(52050, 52933) };
        notification(a_text, a_sound, a_cancelIfQueued);
    }

    // DHUB-217: the game's book reader, BookMenu::OpenBookMenu. CommonLibSSE-NG 8b032fa declares it without a body (its
    // call is the private OpenMenu_Impl); this is the same address b93280e's called (SE 50122, AE 51053), the function
    // Reading.cpp's hook wraps. Game thread.
    inline void OpenBookMenu(const RE::BSString& a_description, const RE::ExtraDataList* a_extraList, RE::TESObjectREFR* a_ref, RE::TESObjectBOOK* a_book,
                             const RE::NiPoint3& a_pos, const RE::NiMatrix3& a_rot, float a_scale, bool a_useDefaultPos)
    {
        using Fn = void(const RE::BSString&, const RE::ExtraDataList*, RE::TESObjectREFR*, RE::TESObjectBOOK*, const RE::NiPoint3&, const RE::NiMatrix3&, float, bool);
        static REL::Relocation<Fn> open{ RELOCATION_ID(50122, 51053) };
        open(a_description, a_extraList, a_ref, a_book, a_pos, a_rot, a_scale, a_useDefaultPos);
    }
}
