#include "core/Requests.h"

#include <cmath>

#include "core/Localization.h"

namespace keepsakes
{
    using json::Value;

    namespace
    {
        Value Toggle(std::string_view a_key, std::string_view a_label, std::string_view a_note, bool a_value, std::string_view a_lang)
        {
            auto v = Value::Obj();
            v.Set("key", Value::Str(std::string(a_key)));
            v.Set("label", Value::Str(std::string(Translate(a_label, a_lang))));
            v.Set("type", Value::Str("toggle"));
            v.Set("value", Value::Boolean(a_value));
            if (!a_note.empty()) v.Set("note", Value::Str(std::string(Translate(a_note, a_lang))));
            return v;
        }

        Value Range(std::string_view a_key, std::string_view a_label, std::string_view a_note, double a_min, double a_max, double a_step, double a_value,
            std::string_view a_lang)
        {
            auto v = Value::Obj();
            v.Set("key", Value::Str(std::string(a_key)));
            v.Set("label", Value::Str(std::string(Translate(a_label, a_lang))));
            v.Set("type", Value::Str("range"));
            v.Set("min", Value::Num(a_min));
            v.Set("max", Value::Num(a_max));
            v.Set("step", Value::Num(a_step));
            v.Set("value", Value::Num(a_value));
            if (!a_note.empty()) v.Set("note", Value::Str(std::string(Translate(a_note, a_lang))));
            return v;
        }

        // a whole, non-negative number within uint32, or nullopt
        std::optional<std::uint32_t> Whole(const Value& a_v)
        {
            if (!a_v.IsNumber()) return std::nullopt;
            const double d = a_v.AsNumber();
            if (d < 0 || d > 4294967295.0 || std::floor(d) != d) return std::nullopt;
            return static_cast<std::uint32_t>(d);
        }
    }

    std::string SettingsSchema(const Settings& a_settings)
    {
        const auto lang = a_settings.Effective();
        auto       options = Value::Arr();
        auto       follow = Value::Obj();
        follow.Set("value", Value::Str(std::string(Settings::kFollow)));
        follow.Set("label", Value::Str(std::string(Translate("Follow DovahHub", lang))));
        options.Push(std::move(follow));
        for (std::size_t i = 0; i < kLanguageCodes.size(); ++i) {
            auto option = Value::Obj();
            option.Set("value", Value::Str(std::string(kLanguageCodes[i])));
            option.Set("label", Value::Str(std::string(kLanguageNames[i])));
            options.Push(std::move(option));
        }
        auto language = Value::Obj();
        language.Set("key", Value::Str("language"));
        language.Set("label", Value::Str(std::string(Translate("Language", lang))));
        language.Set("type", Value::Str("choice"));
        language.Set("options", std::move(options));
        language.Set("value", Value::Str(a_settings.language));
        language.Set("note", Value::Str(std::string(Translate("Follow DovahHub uses DovahHub's language once DovahHub shares it; until then, English.", lang)) +
                                        " " + std::string(Translate("Translations other than English are machine translations; corrections welcome.", lang))));

        auto list = Value::Arr();
        list.Push(std::move(language));
        list.Push(Toggle("posters", "Wanted posters", "A real bounty puts posters with your face up in that hold.", a_settings.posters, lang));
        list.Push(Toggle("trophies", "Trophies", "Your great kills, to mount on the walls of your homes.", a_settings.trophies, lang));
        list.Push(Toggle("letters", "Letters", "People you've met write to you about what happened.", a_settings.letters, lang));
        list.Push(Range("wanted", "Bounty for \"Wanted\"", "Gold of bounty in one hold before posters go up.", 100, 20000, 100, a_settings.posterWanted, lang));
        list.Push(Range("deadOrAlive", "Bounty for \"Dead or alive\"", "Never below the bounty for \"Wanted\". A murder always means \"Wanted for murder\".", 100,
            50000, 100, a_settings.posterDeadOrAlive, lang));
        list.Push(Range("perDay", "Letters a day", "At most this many letters arrive in a game day.", 1, 5, 1, a_settings.lettersPerDay, lang));
        list.Push(Range("perWeek", "Letters a week", "At most this many letters arrive in a game week.", 1, 21, 1, a_settings.lettersPerWeek, lang));
        list.Push(Toggle("warrantyEveryHorse", "A warranty letter for every horse",
            "Off: the stablemaster writes about your horse's extended warranty once a playthrough. On: after every horse you buy.",
            a_settings.warrantyEveryHorse, lang));

        auto schema = Value::Obj();
        schema.Set("title", Value::Str("DovahHub Keepsakes"));
        schema.Set("settings", std::move(list));
        return schema.Dump();
    }

    std::string SettingsValues(const Settings& a_settings)
    {
        auto v = Value::Obj();
        v.Set("language", Value::Str(a_settings.language));
        v.Set("posters", Value::Boolean(a_settings.posters));
        v.Set("trophies", Value::Boolean(a_settings.trophies));
        v.Set("letters", Value::Boolean(a_settings.letters));
        v.Set("wanted", Value::Num(a_settings.posterWanted));
        v.Set("deadOrAlive", Value::Num(a_settings.posterDeadOrAlive));
        v.Set("perDay", Value::Num(a_settings.lettersPerDay));
        v.Set("perWeek", Value::Num(a_settings.lettersPerWeek));
        v.Set("warrantyEveryHorse", Value::Boolean(a_settings.warrantyEveryHorse));
        return v.Dump();
    }

    std::optional<Settings> ApplySetting(const Settings& a_settings, const json::Value& a_payload)
    {
        const auto& key = a_payload["key"];
        const auto& value = a_payload["value"];
        if (!key.IsString()) return std::nullopt;
        const auto& k = key.AsString();
        Settings    s = a_settings;
        if (k == "language") {
            if (!value.IsString()) return std::nullopt;
            if (value.AsString() == Settings::kFollow) s.language = std::string(Settings::kFollow);
            else if (const auto code = LanguageCode(value.AsString()); !code.empty()) s.language = std::string(code);
            else return std::nullopt;
        } else if (k == "posters" || k == "trophies" || k == "letters" || k == "warrantyEveryHorse") {
            if (!value.IsBool()) return std::nullopt;
            (k == "posters" ? s.posters : k == "trophies" ? s.trophies : k == "letters" ? s.letters : s.warrantyEveryHorse) = value.AsBool();
        } else if (k == "wanted" || k == "deadOrAlive" || k == "perDay" || k == "perWeek") {
            const auto n = Whole(value);
            if (!n) return std::nullopt;
            if (k == "wanted") {
                s.posterWanted = *n;
                if (s.posterDeadOrAlive < *n) s.posterDeadOrAlive = *n;  // moving one keeps the order
            } else if (k == "deadOrAlive") {
                s.posterDeadOrAlive = *n;
                if (s.posterWanted > *n) s.posterWanted = *n;
            } else if (k == "perDay") {
                s.lettersPerDay = *n;
                if (s.lettersPerWeek < *n) s.lettersPerWeek = *n;
            } else {
                s.lettersPerWeek = *n;
                if (s.lettersPerDay > *n) s.lettersPerDay = *n;
            }
        } else {
            return std::nullopt;
        }
        s.Clamp();
        return s;
    }

    bool NoteHubLanguage(Settings& a_settings, const json::Value& a_payload)
    {
        const auto& lang = a_payload["language"];
        if (!lang.IsString()) return false;
        const auto code = LanguageCode(lang.AsString());
        if (code.empty() || code == a_settings.lastHubLanguage) return false;
        a_settings.lastHubLanguage = std::string(code);
        return true;
    }
}
