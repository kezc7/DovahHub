#pragma once
// A Journey entry keeps what it is about (a place, a quest, a dragon, a skill, a level), never a sentence:
// the page words it in the player's language when it draws it. Entries saved before kept an English
// sentence ("Discovered Whiterun"); Subject() reads those too. No game types here, so the native tests
// can use it.
#include <string>
#include <string_view>

namespace DovahHub::Journey
{
    struct Subject
    {
        std::string name;   // the place, quest, dragon or skill; the level for a level-up
        std::string value;  // the skill level a skill reached
    };

    // What an entry is about, from its kind, its stored title and its dedupe key ("level:12",
    // "skill:Archery:25", "location:Whiterun", "quest:Skyrim.esm|0001234").
    inline Subject SubjectOf(std::string_view a_kind, std::string_view a_title, std::string_view a_key)
    {
        const auto after = [](std::string_view a_text, std::string_view a_prefix) {
            return a_text.starts_with(a_prefix) ? a_text.substr(a_prefix.size()) : a_text;
        };
        if (a_kind == "level") {
            if (a_key.starts_with("level:")) return { std::string(a_key.substr(6)), {} };
            return { std::string(after(a_title, "Reached level ")), {} };
        }
        if (a_kind == "skill") {
            const auto colon = a_key.rfind(':');
            if (a_key.starts_with("skill:") && colon > 6) {
                return { std::string(a_key.substr(6, colon - 6)), std::string(a_key.substr(colon + 1)) };
            }
            const auto reached = a_title.rfind(" reached ");
            if (reached != std::string_view::npos) {
                return { std::string(a_title.substr(0, reached)), std::string(a_title.substr(reached + 9)) };
            }
            return { std::string(a_title), {} };
        }
        if (a_kind == "location") return { std::string(after(a_title, "Discovered ")), {} };
        if (a_kind == "quest") return { std::string(after(a_title, "Completed ")), {} };
        if (a_kind == "dragon") return { std::string(after(a_title, "Slew ")), {} };
        if (a_kind == "soul") return {};
        return { std::string(a_title), {} };
    }

    // The quest a quest entry's key names ("quest:<form key>"), or empty.
    inline std::string_view QuestKey(std::string_view a_kind, std::string_view a_key)
    {
        return a_kind == "quest" && a_key.starts_with("quest:") ? a_key.substr(6) : std::string_view{};
    }
}
