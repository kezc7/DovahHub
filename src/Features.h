#pragma once
// DHUB-213 (merge cut 1, MERGE-DESIGN.md sections 2 and 5): the features built into DovahHub and their switches,
// DovahHub.ini [Features]. A switch is read once at the start (kPostLoad) and the feature runs, or not, until the game
// closes: a change made on Settings > Features applies at the next start, because hooks can't safely come out mid-game.
// No game types here, so tests/features.cpp covers it.
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace DovahHub::Features
{
    // What DovahHub.ini says. A new install, or a DovahHub.ini from before the merge, has both on (the player's Q3, Q5).
    struct Switches
    {
        bool damage = true;         // [Features] Damage: the combat record, the Damage tab and the API
        bool damageNumbers = true;  // [Features] DamageNumbers: the numbers over the people you fight (with Damage on)
        bool menu = true;           // [Features] ModMenus: DovahMenu's list of mod menus (DHUB-214; the player's Q14: on)
        bool heraldry = true;       // [Features] Heraldry: your coat of arms, the Herald tab and the API (DHUB-215; Q3: on)
        // [Features] Keepsakes: wanted posters, trophies and letters (DHUB-217). Off, with no row on Settings > Features
        // (the player's decision 10): only Keepsakes=true in DovahHub.ini turns it on.
        bool keepsakes = false;

        friend bool operator==(const Switches&, const Switches&) = default;
    };

    // What runs in this session: the switches as they were at the start, less a feature whose old DLL is still loaded.
    struct Running
    {
        bool damage = false;
        bool damageNumbers = false;
        bool oldDamageDll = false;  // DovahDamage.dll was loaded at kPostLoad, so Damage stays off and says why
        bool menu = false;
        bool oldMenuDll = false;    // DovahMenu.dll was loaded at kPostLoad, so the list stays off and says why
        bool menuNoMagelight = false;  // DovahHub isn't on Magelight UI: the list is a Magelight view, so it stays off
        bool heraldry = false;
        bool oldHeraldryDll = false;   // DovahHeraldry.dll was loaded at kPostLoad, so Heraldry stays off and says why
        bool keepsakes = false;
        bool oldKeepsakesDll = false;  // DovahHubKeepsakes.dll was loaded at kPostLoad: Keepsakes stays off (and says why when on)
    };

    // The keys as DovahHub.ini spells them. DovahHub's parser is section-blind (hub/Settings.inc), so they're names no
    // other DovahHub.ini key has.
    inline constexpr std::string_view kDamageKey = "Damage";
    inline constexpr std::string_view kDamageNumbersKey = "DamageNumbers";
    inline constexpr std::string_view kMenuKey = "ModMenus";
    inline constexpr std::string_view kHeraldryKey = "Heraldry";
    inline constexpr std::string_view kKeepsakesKey = "Keepsakes";

    inline std::string_view Trim(std::string_view a_text)
    {
        while (!a_text.empty() && (a_text.front() == ' ' || a_text.front() == '\t' || a_text.front() == '\r')) a_text.remove_prefix(1);
        while (!a_text.empty() && (a_text.back() == ' ' || a_text.back() == '\t' || a_text.back() == '\r')) a_text.remove_suffix(1);
        return a_text;
    }

    // true, false, 1 or 0; anything else is no answer (the key keeps its default).
    inline std::optional<bool> ParseSwitch(std::string_view a_value)
    {
        a_value = Trim(a_value);
        if (a_value == "true" || a_value == "1") return true;
        if (a_value == "false" || a_value == "0") return false;
        return std::nullopt;
    }

    // One key and value from DovahHub.ini into the switches; false when the key isn't a feature switch. a_bad is set
    // when it is one but the value isn't true or false.
    inline bool ReadKey(std::string_view a_key, std::string_view a_value, Switches& a_switches, bool* a_bad = nullptr)
    {
        bool* target = a_key == kDamageKey ? &a_switches.damage : a_key == kDamageNumbersKey ? &a_switches.damageNumbers :
                       a_key == kMenuKey ? &a_switches.menu : a_key == kHeraldryKey ? &a_switches.heraldry :
                       a_key == kKeepsakesKey ? &a_switches.keepsakes : nullptr;
        if (!target) return false;
        if (const auto value = ParseSwitch(a_value)) {
            *target = *value;
        } else if (a_bad) {
            *a_bad = true;
        }
        return true;
    }

    // DovahHub.ini's whole text: its switches, matched by name wherever they sit, as DovahHub's own parser does.
    inline Switches Read(std::string_view a_ini, std::vector<std::string>* a_bad = nullptr)
    {
        Switches switches;
        while (!a_ini.empty()) {
            const auto end = a_ini.find('\n');
            auto line = Trim(a_ini.substr(0, end));
            a_ini = end == std::string_view::npos ? std::string_view{} : a_ini.substr(end + 1);
            if (line.empty() || line.front() == ';' || line.front() == '#' || line.front() == '[') continue;
            const auto equals = line.find('=');
            if (equals == std::string_view::npos) continue;
            const auto key = Trim(line.substr(0, equals));
            bool bad = false;
            if (ReadKey(key, line.substr(equals + 1), switches, &bad) && bad && a_bad) a_bad->emplace_back(key);
        }
        return switches;
    }

    // The [Features] section as DovahHub.ini's writer puts it (hub/Settings.inc).
    inline std::string Section(const Switches& a_switches)
    {
        std::string out = "[Features]\n";
        out += "; Parts of DovahHub you can turn off. A change takes effect the next time you start the game.\n";
        out += "; Damage: your combat record, on Journey > Damage\n";
        out += std::string(kDamageKey) + '=' + (a_switches.damage ? "true" : "false") + '\n';
        out += "; DamageNumbers: the numbers over the people you fight (with Damage on)\n";
        out += std::string(kDamageNumbersKey) + '=' + (a_switches.damageNumbers ? "true" : "false") + '\n';
        out += "; Heraldry: your coat of arms on shields, capes, tabards, barding and banners, on Character > Herald\n";
        out += std::string(kHeraldryKey) + '=' + (a_switches.heraldry ? "true" : "false") + '\n';
        out += "; ModMenus: the list of your mods' menus (Home, or Back and Start on a controller; needs Magelight UI)\n";
        out += std::string(kMenuKey) + '=' + (a_switches.menu ? "true" : "false") + '\n';
        // DHUB-217: Keepsakes has no row yet, so its key is written only once it has been turned on by hand
        if (a_switches.keepsakes) {
            out += "; Keepsakes: wanted posters, trophies and letters, on Integrations > DovahHub Keepsakes\n";
            out += std::string(kKeepsakesKey) + "=true\n";
        }
        return out;
    }

    // At the start: what runs this session.
    // At the start: what runs this session. The list also needs Magelight UI, which is known later (kDataLoaded):
    // NoMagelight turns it off then.
    inline Running Decide(const Switches& a_switches, bool a_oldDamageDll, bool a_oldMenuDll = false, bool a_oldHeraldryDll = false,
                          bool a_oldKeepsakesDll = false)
    {
        Running running;
        running.oldDamageDll = a_oldDamageDll;
        running.damage = a_switches.damage && !a_oldDamageDll;
        running.damageNumbers = running.damage && a_switches.damageNumbers;
        running.oldMenuDll = a_oldMenuDll;
        running.menu = a_switches.menu && !a_oldMenuDll;
        running.oldHeraldryDll = a_oldHeraldryDll;
        running.heraldry = a_switches.heraldry && !a_oldHeraldryDll;
        running.oldKeepsakesDll = a_oldKeepsakesDll;
        running.keepsakes = a_switches.keepsakes && !a_oldKeepsakesDll;
        return running;
    }

    inline void NoMagelight(Running& a_running)
    {
        a_running.menuNoMagelight = true;
        a_running.menu = false;
    }

    // What Settings > Features says under the rows: the switch the player changed since the start, as the next start
    // will have it. An old DLL's note takes the place of a restart note: a restart alone wouldn't turn Damage on.
    enum class Note
    {
        None,
        OldDamageDll,       // "DovahDamage is now part of DovahHub. Untick the old DovahDamage mod..."
        DamageOn,           // "Damage is turned on. Start the game again..."
        DamageOff,          // "Damage is turned off. Start the game again..."
        DamageNumbersOn,    // "Damage numbers are turned on. Start the game again..."
        DamageNumbersOff,   // "Damage numbers are turned off. Start the game again..."
        OldMenuDll,         // "DovahMenu is now part of DovahHub. Untick the old DovahMenu mod..."
        MenuNoMagelight,    // "The list of mod menus needs Magelight UI."
        MenuOn,             // "The list of mod menus is turned on. Start the game again..."
        MenuOff,            // "The list of mod menus is turned off. Start the game again..."
        OldHeraldryDll,     // "DovahHeraldry is now part of DovahHub. Untick the old DovahHeraldry mod..."
        HeraldryOn,         // "Heraldry is turned on. Start the game again..."
        HeraldryOff,        // "Heraldry is turned off. Start the game again..."
    };

    inline Note RestartNote(const Switches& a_chosen, const Running& a_running)
    {
        if (a_running.oldDamageDll) return Note::OldDamageDll;
        if (a_chosen.damage != a_running.damage) return a_chosen.damage ? Note::DamageOn : Note::DamageOff;
        const bool numbers = a_chosen.damage && a_chosen.damageNumbers;
        if (numbers != a_running.damageNumbers) return numbers ? Note::DamageNumbersOn : Note::DamageNumbersOff;
        return Note::None;
    }

    // DHUB-214: the list's own note, under its row. The old DLL first, then Magelight: neither goes away with a restart.
    inline Note MenuNote(const Switches& a_chosen, const Running& a_running)
    {
        if (a_running.oldMenuDll) return Note::OldMenuDll;
        if (a_running.menuNoMagelight && a_chosen.menu) return Note::MenuNoMagelight;
        if (a_chosen.menu != a_running.menu && !a_running.menuNoMagelight) return a_chosen.menu ? Note::MenuOn : Note::MenuOff;
        return Note::None;
    }

    // DHUB-215: Heraldry's own note, under its row
    inline Note HeraldryNote(const Switches& a_chosen, const Running& a_running)
    {
        if (a_running.oldHeraldryDll) return Note::OldHeraldryDll;
        if (a_chosen.heraldry != a_running.heraldry) return a_chosen.heraldry ? Note::HeraldryOn : Note::HeraldryOff;
        return Note::None;
    }

    inline std::string_view NoteKey(Note a_note)
    {
        switch (a_note) {
        case Note::OldDamageDll: return "oldDamageDll";
        case Note::DamageOn: return "damageOn";
        case Note::DamageOff: return "damageOff";
        case Note::DamageNumbersOn: return "damageNumbersOn";
        case Note::DamageNumbersOff: return "damageNumbersOff";
        case Note::OldMenuDll: return "oldMenuDll";
        case Note::MenuNoMagelight: return "menuNoMagelight";
        case Note::MenuOn: return "menuOn";
        case Note::MenuOff: return "menuOff";
        case Note::OldHeraldryDll: return "oldHeraldryDll";
        case Note::HeraldryOn: return "heraldryOn";
        case Note::HeraldryOff: return "heraldryOff";
        default: return "";
        }
    }

    // A feature's own settings file beside DovahHub.ini (section 5). On the first start after the merge the old file
    // is copied byte for byte (the parser is the same code, so the copy is the migration) and never touched again;
    // without one, the built-in default is written. A file already there is kept as it is.
    enum class IniStep
    {
        Kept,
        Copied,
        Default,
        Failed,
    };

    inline IniStep PrepareIni(const std::filesystem::path& a_target, const std::filesystem::path& a_old, std::string_view a_default,
                              std::string& a_detail)
    {
        std::error_code error;
        if (std::filesystem::exists(a_target, error)) return IniStep::Kept;
        std::filesystem::create_directories(a_target.parent_path(), error);
        if (std::filesystem::is_regular_file(a_old, error)) {
            // copied through a temporary file, so a failed copy never leaves half a settings file to be read as defaults
            auto temp = a_target;
            temp += L".tmp";
            std::filesystem::remove(temp, error);
            if (std::filesystem::copy_file(a_old, temp, std::filesystem::copy_options::overwrite_existing, error)) {
                std::filesystem::rename(temp, a_target, error);
                if (!error) return IniStep::Copied;
            }
            a_detail = error.message();
            std::filesystem::remove(temp, error);
            // the default below, so the feature still starts with a file it can save to
        }
        std::ofstream file(a_target, std::ios::binary | std::ios::trunc);
        if (file && (file << a_default) && file.flush()) return IniStep::Default;
        if (a_detail.empty()) a_detail = "could not be written";
        return IniStep::Failed;
    }
}
