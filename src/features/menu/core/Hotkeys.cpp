#include "features/menu/core/Hotkeys.h"

#include "features/menu/core/Catalog.h"
#include "features/menu/core/Ini.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>
#include <fstream>
#include <limits>
#include <sstream>

namespace DovahMenu::Core::Hotkeys
{
    namespace
    {
        std::string ReadFile(const std::filesystem::path& a_path, std::size_t a_maxBytes = 4 << 20)
        {
            std::ifstream in(a_path, std::ios::binary);
            if (!in) {
                return {};
            }
            std::string text;
            text.resize(a_maxBytes);
            in.read(text.data(), static_cast<std::streamsize>(a_maxBytes));
            text.resize(static_cast<std::size_t>(in.gcount()));
            return text;
        }

        void AppendUtf8(std::string& a_out, char32_t a_code)
        {
            if (a_code < 0x80) {
                a_out += static_cast<char>(a_code);
            } else if (a_code < 0x800) {
                a_out += static_cast<char>(0xC0 | (a_code >> 6));
                a_out += static_cast<char>(0x80 | (a_code & 0x3F));
            } else if (a_code < 0x10000) {
                a_out += static_cast<char>(0xE0 | (a_code >> 12));
                a_out += static_cast<char>(0x80 | ((a_code >> 6) & 0x3F));
                a_out += static_cast<char>(0x80 | (a_code & 0x3F));
            } else {
                a_out += static_cast<char>(0xF0 | (a_code >> 18));
                a_out += static_cast<char>(0x80 | ((a_code >> 12) & 0x3F));
                a_out += static_cast<char>(0x80 | ((a_code >> 6) & 0x3F));
                a_out += static_cast<char>(0x80 | (a_code & 0x3F));
            }
        }

        // UTF-16 (LE or BE, by its byte-order mark) to UTF-8; unpaired surrogates become U+FFFD.
        std::string Utf16ToUtf8(std::string_view a_bytes, bool a_bigEndian)
        {
            std::string out;
            out.reserve(a_bytes.size() / 2);
            const auto unit = [&](std::size_t i) -> char16_t {
                const auto a = static_cast<unsigned char>(a_bytes[i]), b = static_cast<unsigned char>(a_bytes[i + 1]);
                return static_cast<char16_t>(a_bigEndian ? (a << 8) | b : (b << 8) | a);
            };
            for (std::size_t i = 0; i + 1 < a_bytes.size(); i += 2) {
                const char16_t u = unit(i);
                if (u >= 0xD800 && u <= 0xDBFF && i + 3 < a_bytes.size()) {
                    const char16_t low = unit(i + 2);
                    if (low >= 0xDC00 && low <= 0xDFFF) {
                        AppendUtf8(out, 0x10000 + ((static_cast<char32_t>(u) - 0xD800) << 10) + (low - 0xDC00));
                        i += 2;
                        continue;
                    }
                }
                AppendUtf8(out, (u >= 0xD800 && u <= 0xDFFF) ? 0xFFFD : u);
            }
            return out;
        }

        std::string_view Trim(std::string_view a_text)
        {
            while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.front()))) {
                a_text.remove_prefix(1);
            }
            while (!a_text.empty() && std::isspace(static_cast<unsigned char>(a_text.back()))) {
                a_text.remove_suffix(1);
            }
            return a_text;
        }

        const std::string* Find(const Dictionary& a_dictionary, const std::string& a_key)
        {
            if (const auto it = a_dictionary.find(a_key); it != a_dictionary.end()) {
                return &it->second;
            }
            const auto lower = ToLower(a_key);
            for (const auto& [key, text] : a_dictionary) {
                if (ToLower(key) == lower) {
                    return &text;
                }
            }
            return nullptr;
        }

        const std::string* Lookup(const std::string& a_key, const Dictionary& a_primary, const Dictionary& a_english)
        {
            if (const auto* hit = Find(a_primary, a_key)) {
                return hit;
            }
            return Find(a_english, a_key);
        }

        // A translation file for a_base in a_language, if there is one (the game ships them as
        // Interface\Translations\<plugin>_<LANGUAGE>.txt).
        Dictionary LoadDictionary(const std::filesystem::path& a_data, const std::vector<std::string>& a_bases, std::string_view a_language)
        {
            Dictionary all;
            for (const auto& base : a_bases) {
                if (base.empty()) {
                    continue;
                }
                const auto path = a_data / "Interface" / "Translations" / (base + "_" + std::string(a_language) + ".txt");
                std::error_code error;
                if (!std::filesystem::is_regular_file(path, error)) {
                    continue;
                }
                for (auto& [key, text] : ParseTranslations(ReadFile(path))) {
                    all.emplace(key, std::move(text));  // the first file to give a key wins
                }
            }
            return all;
        }

        // Every "type": "keymap" object under a_node, in the file's order where it has one (arrays).
        void CollectKeymaps(const Json& a_node, std::vector<const Json*>& a_out, int a_depth = 0)
        {
            if (a_depth > 32) {
                return;
            }
            if (a_node.isObject()) {
                if (a_node.text("type") == "keymap") {
                    a_out.push_back(&a_node);
                    return;
                }
                for (const auto& [key, value] : a_node.asObject()) {
                    CollectKeymaps(value, a_out, a_depth + 1);
                }
            } else if (a_node.isArray()) {
                for (const auto& value : a_node.asArray()) {
                    CollectKeymaps(value, a_out, a_depth + 1);
                }
            }
        }

        std::optional<long long> ToKeyInteger(double a_value)
        {
            // The upper bound is exclusive because double rounds LLONG_MAX up to 2^63.
            // DHUB-214: parenthesised, and not called min: DovahHub's precompiled header has windows.h's min macro
            constexpr auto lowest = static_cast<double>((std::numeric_limits<long long>::min)());
            if (!std::isfinite(a_value) || a_value < lowest || a_value >= -lowest) {
                return std::nullopt;
            }
            return static_cast<long long>(a_value);
        }

        std::optional<long long> ParseInt(std::string_view a_text)
        {
            a_text = Trim(a_text);
            if (a_text.empty()) {
                return std::nullopt;
            }
            try {
                std::size_t used = 0;
                const double value = std::stod(std::string(a_text), &used);
                return used == 0 ? std::nullopt : ToKeyInteger(value);
            } catch (...) {
                return std::nullopt;
            }
        }
    }

    Dictionary ParseTranslations(std::string_view a_bytes)
    {
        std::string text;
        if (a_bytes.size() >= 2 && static_cast<unsigned char>(a_bytes[0]) == 0xFF && static_cast<unsigned char>(a_bytes[1]) == 0xFE) {
            text = Utf16ToUtf8(a_bytes.substr(2), false);
        } else if (a_bytes.size() >= 2 && static_cast<unsigned char>(a_bytes[0]) == 0xFE && static_cast<unsigned char>(a_bytes[1]) == 0xFF) {
            text = Utf16ToUtf8(a_bytes.substr(2), true);
        } else {
            if (a_bytes.size() >= 3 && a_bytes.substr(0, 3) == "\xEF\xBB\xBF") {
                a_bytes.remove_prefix(3);
            }
            text = std::string(a_bytes);
        }
        Dictionary out;
        std::istringstream lines(text);
        for (std::string line; std::getline(lines, line);) {
            const auto tab = line.find('\t');
            if (tab == std::string::npos) {
                continue;
            }
            const auto key = Trim(std::string_view(line).substr(0, tab));
            const auto value = Trim(std::string_view(line).substr(tab + 1));
            if (!key.empty() && key.front() == '$') {
                out.emplace(std::string(key), std::string(value));
            }
        }
        return out;
    }

    std::string Translate(std::string_view a_text, const Dictionary& a_primary, const Dictionary& a_english)
    {
        const std::string text(Trim(a_text));
        if (text.empty()) {
            return {};
        }
        if (text.front() == '$') {
            // "$Group {1}": the key is "$Group {}", and "1" goes into its "{}".
            std::string key;
            std::vector<std::string> parameters;
            for (std::size_t i = 0; i < text.size(); ++i) {
                if (text[i] == '{') {
                    const auto end = text.find('}', i);
                    if (end != std::string::npos) {
                        parameters.push_back(text.substr(i + 1, end - i - 1));
                        key += "{}";
                        i = end;
                        continue;
                    }
                }
                key += text[i];
            }
            if (const auto* hit = Lookup(key, a_primary, a_english)) {
                std::string out;
                std::size_t next = 0;
                for (std::size_t i = 0; i < hit->size(); ++i) {
                    if (hit->compare(i, 2, "{}") == 0 && next < parameters.size()) {
                        const auto& parameter = parameters[next++];
                        out += !parameter.empty() && parameter.front() == '$' ? Translate(parameter, a_primary, a_english) : parameter;
                        ++i;
                        continue;
                    }
                    out += (*hit)[i];
                }
                return out;
            }
            if (const auto* hit = Lookup(text, a_primary, a_english)) {
                return *hit;
            }
            return text.substr(1);
        }
        // Plain text with "{$Key}" parts: each part translated on its own.
        std::string out;
        for (std::size_t i = 0; i < text.size(); ++i) {
            if (text.compare(i, 2, "{$") == 0) {
                const auto end = text.find('}', i);
                if (end != std::string::npos) {
                    out += Translate(text.substr(i + 1, end - i - 1), a_primary, a_english);
                    i = end;
                    continue;
                }
            }
            out += text[i];
        }
        return out;
    }

    std::string KeyName(std::uint32_t a_code)
    {
        struct Named
        {
            std::uint32_t code;
            const char* name;
        };
        static constexpr Named kNames[]{
            { 0x01, "Esc" }, { 0x0C, "-" }, { 0x0D, "=" }, { 0x0E, "Backspace" }, { 0x0F, "Tab" }, { 0x1A, "[" }, { 0x1B, "]" },
            { 0x1C, "Enter" }, { 0x1D, "Left Ctrl" }, { 0x27, ";" }, { 0x28, "'" }, { 0x29, "~" }, { 0x2A, "Left Shift" },
            { 0x2B, "\\" }, { 0x33, "," }, { 0x34, "." }, { 0x35, "/" }, { 0x36, "Right Shift" }, { 0x37, "Num *" },
            { 0x38, "Left Alt" }, { 0x39, "Space" }, { 0x3A, "Caps Lock" }, { 0x45, "Num Lock" }, { 0x46, "Scroll Lock" },
            { 0x47, "Num 7" }, { 0x48, "Num 8" }, { 0x49, "Num 9" }, { 0x4A, "Num -" }, { 0x4B, "Num 4" }, { 0x4C, "Num 5" },
            { 0x4D, "Num 6" }, { 0x4E, "Num +" }, { 0x4F, "Num 1" }, { 0x50, "Num 2" }, { 0x51, "Num 3" }, { 0x52, "Num 0" },
            { 0x53, "Num ." }, { 0x57, "F11" }, { 0x58, "F12" }, { 0x64, "F13" }, { 0x65, "F14" }, { 0x66, "F15" },
            { 0x9C, "Num Enter" }, { 0x9D, "Right Ctrl" }, { 0xB5, "Num /" }, { 0xB7, "Print Screen" }, { 0xB8, "Right Alt" },
            { 0xC5, "Pause" }, { 0xC7, "Home" }, { 0xC8, "Up" }, { 0xC9, "Page Up" }, { 0xCB, "Left" }, { 0xCD, "Right" },
            { 0xCF, "End" }, { 0xD0, "Down" }, { 0xD1, "Page Down" }, { 0xD2, "Insert" }, { 0xD3, "Delete" },
            { 0xDB, "Left Windows" }, { 0xDC, "Right Windows" }, { 0xDD, "Menu" },
            // SKSE's numbering past the keyboard: mouse buttons, the wheel, then the controller.
            { 256, "Left Mouse" }, { 257, "Right Mouse" }, { 258, "Middle Mouse" }, { 259, "Mouse 4" }, { 260, "Mouse 5" },
            { 261, "Mouse 6" }, { 262, "Mouse 7" }, { 263, "Mouse 8" }, { 264, "Mouse Wheel Up" }, { 265, "Mouse Wheel Down" },
            { 266, "D-pad Up" }, { 267, "D-pad Down" }, { 268, "D-pad Left" }, { 269, "D-pad Right" }, { 270, "Start" },
            { 271, "Back" }, { 272, "Left Stick" }, { 273, "Right Stick" }, { 274, "LB" }, { 275, "RB" }, { 276, "A" },
            { 277, "B" }, { 278, "X" }, { 279, "Y" }, { 280, "LT" }, { 281, "RT" },
        };
        for (const auto& named : kNames) {
            if (named.code == a_code) {
                return named.name;
            }
        }
        // Letters, digits and F1-F10 read as Keys spells them.
        if ((a_code >= 0x02 && a_code <= 0x0B) || (a_code >= 0x10 && a_code <= 0x19) || (a_code >= 0x1E && a_code <= 0x26) ||
            (a_code >= 0x2C && a_code <= 0x32) || (a_code >= 0x3B && a_code <= 0x44)) {
            return Keys::ToName(a_code);
        }
        return std::format("Key {}", a_code);
    }

    std::string WhyNotSendable(std::uint32_t a_code)
    {
        if (a_code == 0 || a_code > 281) {
            return std::format("{} isn't a key code", a_code);
        }
        if (a_code == Keys::kEscape) {
            return "it's Esc, which closes menus";
        }
        if (a_code == 264 || a_code == 265) {
            return std::format("it's on the {}, which DovahMenu can't press", KeyName(a_code));
        }
        if (a_code >= 266) {
            return std::format("it's on a controller button ({}); DovahMenu presses keyboard keys and mouse buttons only", KeyName(a_code));
        }
        return {};
    }

    std::vector<Hotkey> Scan(const std::filesystem::path& a_data, std::string_view a_language, std::vector<std::string>* a_skipped)
    {
        std::vector<Hotkey> out;
        const auto skip = [&](std::string a_line) {
            if (a_skipped) {
                a_skipped->push_back(std::move(a_line));
            }
        };
        const auto configs = a_data / "MCM" / "Config";
        std::error_code error;
        if (!std::filesystem::is_directory(configs, error)) {
            return out;
        }
        std::vector<std::filesystem::path> folders;
        for (const auto& folder : std::filesystem::directory_iterator(configs, error)) {
            if (folder.is_directory(error)) {
                folders.push_back(folder.path());
            }
        }
        std::ranges::sort(folders, [](const auto& a, const auto& b) { return ToLower(a.filename().string()) < ToLower(b.filename().string()); });

        struct Mod
        {
            std::string name;
            std::vector<Hotkey> keys;
        };
        std::vector<Mod> mods;
        for (const auto& folderPath : folders) {
            const std::string folder = folderPath.filename().string();
            const auto configPath = folderPath / "config.json";
            if (!std::filesystem::is_regular_file(configPath, error)) {
                continue;
            }
            std::string text = ReadFile(configPath);
            if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0) {
                text.erase(0, 3);
            }
            std::string parseError;
            const auto config = Json::Parse(text, &parseError);
            if (!config || !config->isObject()) {
                skip(std::format("{}: its config.json can't be read ({})", folder, parseError.empty() ? "not a JSON object" : parseError));
                continue;
            }
            std::vector<const Json*> keymaps;
            CollectKeymaps(*config, keymaps);
            if (keymaps.empty()) {
                continue;
            }
            const std::string modName = config->text("modName", folder);
            const auto primary = LoadDictionary(a_data, { modName, folder }, a_language);
            const auto english = ToLower(a_language) == "english" ? Dictionary{} : LoadDictionary(a_data, { modName, folder }, "ENGLISH");
            Mod mod;
            mod.name = Translate(config->text("displayName", modName), primary, english);
            if (mod.name.empty()) {
                mod.name = folder;
            }
            const auto defaults = Ini::Parse(ReadFile(folderPath / "settings.ini"));
            const auto player = Ini::Parse(ReadFile(a_data / "MCM" / "Settings" / (folder + ".ini")));

            for (const auto* keymap : keymaps) {
                const std::string id = keymap->text("id");
                std::string label = Translate(keymap->text("text"), primary, english);
                if (label.empty()) {
                    label = id;
                }
                const auto where = std::format("{}: \"{}\"", mod.name, label);
                const Json& options = (*keymap)["valueOptions"];
                const std::string source = options.text("sourceType");
                if (source != "ModSettingInt") {
                    skip(source.empty() ? std::format("{}: its key is kept by the mod's own script (no valueOptions source DovahMenu can read)", where) :
                                          std::format("{}: its key is kept as {}; DovahMenu reads ModSettingInt keys only", where, source));
                    continue;
                }
                const auto colon = id.find(':');
                if (id.empty() || colon == std::string::npos || colon == 0 || colon + 1 == id.size()) {
                    skip(std::format("{}: its id \"{}\" isn't \"<key>:<section>\"", where, id));
                    continue;
                }
                const auto key = id.substr(0, colon), section = id.substr(colon + 1);
                std::optional<long long> value;
                std::string from;
                if (const auto set = player.get(section, key)) {
                    value = ParseInt(*set);
                    from = "player";
                } else if (const auto fallback = defaults.get(section, key)) {
                    value = ParseInt(*fallback);
                    from = "default";
                } else if (options["defaultValue"].isNumber()) {
                    value = ToKeyInteger(options["defaultValue"].asNumber());
                    from = "config";
                }
                if (!value) {
                    // DMN-62: a value that is there but isn't a whole number a key code can be says so.
                    skip(from.empty() ? std::format("{}: no key in MCM\\Settings\\{}.ini or its settings.ini", where, folder) :
                                        std::format("{}: its key ({} value) isn't a whole number in range", where,
                                                    from == "player" ? "MCM\\Settings\\" + folder + ".ini" :
                                                    from == "default" ? std::string("its settings.ini") : std::string("its config.json")));
                    continue;
                }
                if (*value <= 0) {
                    skip(std::format("{}: no key bound", where));
                    continue;
                }
                const auto code = static_cast<std::uint32_t>(std::min<long long>(*value, 0xFFFFFFFF));
                if (const auto why = WhyNotSendable(code); !why.empty()) {
                    skip(std::format("{}: {}", where, why));
                    continue;
                }
                Hotkey hotkey;
                hotkey.id = folder + ":" + id;
                hotkey.folder = folder;
                hotkey.mod = mod.name;
                hotkey.label = std::move(label);
                hotkey.code = code;
                hotkey.from = from;
                mod.keys.push_back(std::move(hotkey));
            }
            if (!mod.keys.empty()) {
                mods.push_back(std::move(mod));
            }
        }
        std::ranges::stable_sort(mods, [](const Mod& a, const Mod& b) { return ToLower(a.name) < ToLower(b.name); });
        for (auto& mod : mods) {
            for (auto& key : mod.keys) {
                out.push_back(std::move(key));
            }
        }
        return out;
    }

    std::vector<Hotkey> ParseCustom(const std::vector<std::pair<std::string, std::string>>& a_lines, std::vector<std::string>* a_skipped)
    {
        const auto skip = [&](const std::string& a_line) {
            if (a_skipped) {
                a_skipped->push_back(a_line);
            }
        };
        std::vector<Hotkey> out;
        for (const auto& [name, value] : a_lines) {
            const auto colon = name.find(':');
            const auto group = std::string(Trim(colon == std::string::npos ? std::string_view() : std::string_view(name).substr(0, colon)));
            const auto label = std::string(Trim(colon == std::string::npos ? std::string_view() : std::string_view(name).substr(colon + 1)));
            const auto where = std::format("[CustomHotkeys] {}={}", name, value);
            if (group.empty() || label.empty()) {
                skip(std::format("{}: write it as <Group>:<Label>=<Key>, e.g. Photo Mode:Toggle photo mode=F12", where));
                continue;
            }
            const auto chord = Keys::ParseChord(value);
            if (!chord || chord->empty()) {
                skip(std::format("{}: \"{}\" isn't a key (try F12, Shift+X or a scancode)", where, value));
                continue;
            }
            if (const auto why = WhyNotSendable(chord->key); !why.empty()) {
                skip(std::format("{}: {}", where, why));
                continue;
            }
            Hotkey hotkey;
            hotkey.id = "custom:" + group + ":" + label;
            if (std::ranges::any_of(out, [&](const Hotkey& h) { return ToLower(h.id) == ToLower(hotkey.id); })) {
                skip(std::format("{}: {}:{} is listed twice; the first is kept", where, group, label));
                continue;
            }
            hotkey.folder = "custom:" + group;
            hotkey.mod = group;
            hotkey.label = label;
            hotkey.code = chord->key;
            hotkey.modifiers = chord->modifiers;
            hotkey.from = "DovahHub-Menu.ini";
            hotkey.custom = true;
            out.push_back(std::move(hotkey));
        }
        return out;
    }

    std::string KeyText(const Hotkey& a_hotkey)
    {
        return a_hotkey.modifiers.empty() ? KeyName(a_hotkey.code) : Keys::ChordName(Keys::Chord{ a_hotkey.modifiers, a_hotkey.code });
    }

    void SortByMod(std::vector<Hotkey>& a_hotkeys)
    {
        std::ranges::stable_sort(a_hotkeys, [](const Hotkey& a, const Hotkey& b) { return ToLower(a.mod) < ToLower(b.mod); });
    }

    void MarkShared(std::vector<Hotkey>& a_hotkeys, const std::vector<std::pair<std::uint32_t, std::string>>& a_others)
    {
        for (auto& hotkey : a_hotkeys) {
            hotkey.shared.clear();
            for (const auto& other : a_hotkeys) {
                // DMN-61: Shift+X and X are different presses.
                if (&other != &hotkey && other.code == hotkey.code && other.modifiers == hotkey.modifiers) {
                    hotkey.shared.push_back(other.mod + ": " + other.label);
                }
            }
            if (!hotkey.modifiers.empty()) {
                continue;  // the others are single keys
            }
            for (const auto& [code, who] : a_others) {
                if (code == hotkey.code) {
                    hotkey.shared.push_back(who);
                }
            }
        }
    }

    Json ToJson(const std::vector<Hotkey>& a_hotkeys, const std::set<std::string>& a_hidden)
    {
        Json::Array array;
        array.reserve(a_hotkeys.size());
        for (const auto& hotkey : a_hotkeys) {
            Json::Object o;
            o["id"] = hotkey.id;
            o["mod"] = hotkey.mod;
            o["label"] = hotkey.label;
            o["key"] = KeyText(hotkey);
            if (hotkey.custom) {
                o["custom"] = true;  // DMN-61: the page notes "from DovahHub-Menu.ini" on its group
            }
            if (a_hidden.contains(ToLower(hotkey.id))) {
                o["hidden"] = true;
            }
            if (!hotkey.shared.empty()) {
                Json::Array shared;
                for (const auto& who : hotkey.shared) {
                    shared.push_back(Json(who));
                }
                o["shared"] = Json(std::move(shared));
            }
            array.push_back(Json(std::move(o)));
        }
        return Json(std::move(array));
    }

    std::string Summary(const std::vector<Hotkey>& a_hotkeys, std::size_t a_skipped)
    {
        std::set<std::string> mods;
        std::size_t shared = 0;
        for (const auto& hotkey : a_hotkeys) {
            mods.insert(ToLower(hotkey.folder));
            shared += hotkey.shared.empty() ? 0 : 1;
        }
        return std::format("{} hotkeys from {} mods, {} of them on a key something else also uses; {} left out", a_hotkeys.size(), mods.size(), shared,
                           a_skipped);
    }
}
