#pragma once
// Text native shows outside DovahHub's page (HUD lines, the browser pairing page), in DovahHub's
// language. It reads the catalogue the page ships (translations/en.js and translations/<code>.js), so the
// words are the page's own. A sentence built with Ui() is translated from its template and parts; any
// other text, or a language without its file, stays English. No game types here, so the native tests can
// use it.
#include "UiText.h"
#include "third_party/nlohmann/json.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>

namespace DovahHub::NativeText
{
    struct Source
    {
        std::function<std::filesystem::path()> root;  // the page's folder, with translations/
        std::function<std::string()> language;        // DovahHub's language code
    };

    namespace Detail
    {
        inline Source source;
        inline std::mutex mutex;
        inline std::map<std::string, std::map<std::string, std::string>> tables;  // code -> English -> words

        inline nlohmann::json ReadObject(const std::filesystem::path& a_file)
        {
            std::ifstream in(a_file, std::ios::binary);
            const std::string text{ std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
            const auto open = text.find('{'), close = text.rfind('}');
            if (open == std::string::npos || close == std::string::npos || close <= open) return nlohmann::json::object();
            auto value = nlohmann::json::parse(text.substr(open, close - open + 1), nullptr, false);
            return value.is_object() ? value : nlohmann::json::object();
        }

        // English text -> that language's words, keyed through the catalogue's message keys.
        inline const std::map<std::string, std::string>& Table(const std::string& a_code)
        {
            const std::lock_guard lock{ mutex };
            if (const auto found = tables.find(a_code); found != tables.end()) return found->second;
            std::map<std::string, std::string> table;
            if (source.root) {
                const auto folder = source.root() / "translations";
                const auto english = ReadObject(folder / "en.js");
                const auto words = ReadObject(folder / (a_code + ".js"));
                if (english.contains("source") && english["source"].is_object()) {
                    for (const auto& [key, text] : english["source"].items()) {
                        if (const auto found = words.find(key); text.is_string() && found != words.end() && found->is_string()) {
                            table.emplace(text.get<std::string>(), found->get<std::string>());
                        }
                    }
                }
            }
            return tables.emplace(a_code, std::move(table)).first->second;
        }

        inline std::string Code()
        {
            auto code = source.language ? source.language() : std::string("en");
            const bool plain = !code.empty() && code.size() <= 8 &&
                std::all_of(code.begin(), code.end(), [](char c) { return std::isalpha(static_cast<unsigned char>(c)) || c == '-'; });
            return plain ? code : std::string("en");
        }
    }

    inline void Configure(Source a_source)
    {
        const std::lock_guard lock{ Detail::mutex };
        Detail::source = std::move(a_source);
        Detail::tables.clear();
    }

    inline std::string Language() { return Detail::Code(); }

    // A catalogue phrase in DovahHub's language; anything the catalogue doesn't have, as it is.
    inline std::string Phrase(std::string_view a_english)
    {
        const auto code = Detail::Code();
        if (code == "en") return std::string(a_english);
        const auto& table = Detail::Table(code);
        const auto found = table.find(std::string(a_english));
        return found != table.end() ? found->second : std::string(a_english);
    }

    // Text native built: a phrase, or a sentence Ui() made, translated from its template and parts (parts
    // that are phrases or sentences themselves too). Names and records inside stay as they are.
    inline std::string Text(std::string_view a_text, int a_depth = 0)
    {
        if (Detail::Code() == "en" || a_depth > 4) return std::string(a_text);
        if (const auto phrase = Phrase(a_text); phrase != a_text) return phrase;
        const auto built = UiText::Recent(a_text);
        if (!built) return std::string(a_text);
        std::vector<std::string> parts;
        for (const auto& part : built->parts) parts.push_back(Text(part, a_depth + 1));
        return UiText::Fill(Phrase(built->templ), parts);
    }
}
