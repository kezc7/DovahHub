#include "pch.h"
#include "GameText.h"

#include <algorithm>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>

// DHUB-195: moved from main.cpp's hub/Skills.inc as it was, into a translation unit of its own.
namespace DovahHub::GameText
{
    // A "$Key" name through the game's translation table (the one CSF and the menus use);
    // anything else as is. Loose translation files (Data\Interface\Translations, UTF-16 LE
    // "$key<TAB>text" lines) are read once, keyed lower-case.
    const std::unordered_map<std::wstring, std::wstring>& LooseTranslations()
    {
        static std::unordered_map<std::wstring, std::wstring> table;
        static std::once_flag once;
        std::call_once(once, []() {
            std::string language = "ENGLISH";
            if (auto* ini = RE::INISettingCollection::GetSingleton()) {
                if (auto* setting = ini->GetSetting("sLanguage:General"); setting && setting->GetString() && *setting->GetString()) {
                    language = setting->GetString();
                }
            }
            std::transform(language.begin(), language.end(), language.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            std::error_code ec;
            for (const auto& file : std::filesystem::directory_iterator("Data/Interface/Translations", ec)) {
                auto name = file.path().filename().string();
                std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
                if (!name.ends_with("_" + language + ".TXT")) {
                    continue;
                }
                std::ifstream in(file.path(), std::ios::binary);
                const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                if (bytes.size() < 2 || static_cast<unsigned char>(bytes[0]) != 0xFF || static_cast<unsigned char>(bytes[1]) != 0xFE) {
                    continue;
                }
                std::wstring content((bytes.size() - 2) / 2, L'\0');
                std::memcpy(content.data(), bytes.data() + 2, content.size() * 2);
                std::size_t start = 0;
                while (start < content.size()) {
                    auto stop = content.find(L'\n', start);
                    if (stop == std::wstring::npos) {
                        stop = content.size();
                    }
                    std::wstring line = content.substr(start, stop - start);
                    start = stop + 1;
                    if (!line.empty() && line.back() == L'\r') {
                        line.pop_back();
                    }
                    const auto tab = line.find(L'\t');
                    if (tab == std::wstring::npos || line.empty() || line[0] != L'$') {
                        continue;
                    }
                    std::wstring key = line.substr(0, tab);
                    for (auto& c : key) {
                        c = static_cast<wchar_t>(std::towlower(c));
                    }
                    table.emplace(std::move(key), line.substr(tab + 1));
                }
            }
            logger::info("DovahHub: translations: {} strings from loose {} files", table.size(), language);
        });
        return table;
    }

    // "$Key" -> the text the game shows. First the game's own translator, called the way its
    // text fields call it (GFxTranslator::Translate into a stack buffer, so nothing is allocated
    // across modules); this works whatever translator is installed. Then a case-insensitive walk
    // of the BSScaleformTranslator table if there is one (its find() misses keys), then the
    // loose files.
    std::string TranslateUiText(const std::string& text)
    {
        if (text.empty() || text[0] != '$') {
            return text;
        }
        const int wideLength = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
        std::wstring wide(static_cast<std::size_t>((std::max)(wideLength, 0)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), wideLength);
        const auto lower = [](std::wstring a_text) {
            for (auto& c : a_text) {
                c = static_cast<wchar_t>(std::towlower(c));
            }
            return a_text;
        };
        const auto toUtf8 = [](std::wstring_view a_value) {
            const int length = WideCharToMultiByte(CP_UTF8, 0, a_value.data(), static_cast<int>(a_value.size()), nullptr, 0, nullptr, nullptr);
            std::string out(static_cast<std::size_t>((std::max)(length, 0)), '\0');
            WideCharToMultiByte(CP_UTF8, 0, a_value.data(), static_cast<int>(a_value.size()), out.data(), length, nullptr, nullptr);
            return out;
        };

        auto* manager = RE::BSScaleformManager::GetSingleton();
        auto* loader = manager ? manager->loader : nullptr;
        auto* translator = loader ? loader->GetStateAddRef<RE::GFxTranslator>(RE::GFxState::StateType::kTranslator) : nullptr;
        std::wstring found;
        if (translator) {
            static RE::GFxWStringBuffer::Reserve<4096> reserve;  // game thread only
            static std::mutex translateMutex;
            const std::lock_guard lock{ translateMutex };
            RE::GFxWStringBuffer buffer(reserve);
            RE::GFxTranslator::TranslateInfo info;
            info.key = wide.c_str();
            info.result = &buffer;
            translator->Translate(&info);
            if (buffer.c_str() && buffer.length() > 0 && buffer.length() < 4096) {
                const std::wstring result(buffer.c_str(), buffer.length());
                if (result != wide) {
                    found = result;
                }
            }
            static bool logged = false;
            if (!logged) {
                logged = true;
                logger::info("DovahHub: translations: the game's translator {} ({} -> {})",
                             skyrim_cast<RE::BSScaleformTranslator*>(translator) ? "is the game's own" : "is another kind",
                             text, found.empty() ? std::string("(nothing)") : toUtf8(found));
            }
        }
        if (found.empty()) {
            if (auto* scaleform = translator ? skyrim_cast<RE::BSScaleformTranslator*>(translator) : nullptr) {
                static std::unordered_map<std::wstring, std::wstring> cache;
                static std::size_t cachedFrom = 0;
                static std::mutex cacheMutex;
                const std::lock_guard lock{ cacheMutex };
                const auto size = scaleform->translator.translationMap.size();
                if (size != cachedFrom) {
                    cache.clear();
                    for (const auto& [key, entry] : scaleform->translator.translationMap) {
                        if (key.c_str() && entry.c_str()) {
                            cache.emplace(lower(key.c_str()), entry.c_str());
                        }
                    }
                    cachedFrom = size;
                }
                if (const auto it = cache.find(lower(wide)); it != cache.end()) {
                    found = it->second;
                }
            }
        }
        if (translator) {
            translator->Release();
        }
        if (found.empty()) {
            const auto& loose = LooseTranslations();
            if (const auto it = loose.find(lower(wide)); it != loose.end()) {
                found = it->second;
            }
        }
        return found.empty() ? text.substr(1) : toUtf8(found);
    }
}
