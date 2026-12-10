#pragma once
#include <filesystem>
#include <string_view>

namespace DovahMenu::Core
{
    // Same-directory replacement: a failed write leaves the previous file intact.
    bool AtomicWrite(const std::filesystem::path& a_path, std::string_view a_text);
}
