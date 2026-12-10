#include "features/menu/core/File.h"
#include <atomic>
#include <fstream>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif

namespace DovahMenu::Core
{
    bool AtomicWrite(const std::filesystem::path& a_path, std::string_view a_text)
    {
        static std::atomic<unsigned long> serial{0};
        std::error_code ec;
        std::filesystem::create_directories(a_path.parent_path(), ec);
        if (ec) { return false; }
        auto temporary = a_path;
#ifdef _WIN32
        temporary += ".tmp." + std::to_string(GetCurrentProcessId()) + "." + std::to_string(++serial);
        const auto file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) { return false; }
        DWORD written = 0;
        const bool writtenAll = WriteFile(file, a_text.data(), static_cast<DWORD>(a_text.size()), &written, nullptr) && written == a_text.size();
        const bool flushed = writtenAll && FlushFileBuffers(file);
        const bool closed = CloseHandle(file) != 0;
        const bool replaced = flushed && closed && MoveFileExW(temporary.c_str(), a_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
#else
        temporary += ".tmp." + std::to_string(++serial);
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file.write(a_text.data(), static_cast<std::streamsize>(a_text.size()));
        file.flush();
        const bool writtenAll = file.good();
        file.close();
        if (writtenAll && !file.fail()) { std::filesystem::rename(temporary, a_path, ec); }
        const bool replaced = writtenAll && !file.fail() && !ec;
#endif
        if (!replaced) { std::filesystem::remove(temporary, ec); }
        return replaced;
    }
}
