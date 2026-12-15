#include "Settings.h"
#include "features/heraldry/core/PathText.h"

#include "features/menu/core/ComboSetting.h"
#include "features/menu/core/Ini.h"
#include "features/menu/core/Keys.h"
#include "features/menu/core/Lists.h"
#include "features/menu/core/File.h"
#include "features/menu/core/Locale.h"
#include "features/menu/core/Transaction.h"
#include "GameThread.h"
#include "Hub.h"
#include "HubLink.h"
#include "English.h"
#include "PadChords.h"

#include <fstream>
#include <sstream>

namespace DovahMenu::Settings
{
    namespace
    {
        namespace Keys = DovahMenu::Core::Keys;
        namespace Combo = DovahMenu::Core::Combo;
        using DovahMenu::Core::Json;

        Values g_values;
        std::string g_hubLanguage;  // DovahHub's, "" without DovahHub
        Json g_english = Json::Parse(kDovahMenuEnglish).value_or(Json{});
        Json g_selected;

        // Written the first time DovahMenu runs without an INI. Not shipped inside the mod on purpose: under
        // Mod Organizer a new file lands in Overwrite, so the player's keys survive reinstalling the mod.
        constexpr const char* kDefaultIni =
            "; DovahMenu settings. Edit while the game is closed.\r\n"
            "\r\n"
            "[General]\r\n"
            "; The key that opens DovahMenu. A key name (Home, Insert, F11, Numpad0, Grave, N ...) or a\r\n"
            "; DirectInput scancode (199). PageUp is Magelight's own toggle key and cannot be used.\r\n"
            "Hotkey=Home\r\n"
            "; The controller combo that opens it: LB+X (hold LB, press X), Back+Start, Back+Y or Off.\r\n"
            "ControllerCombo=LB+X\r\n"
            "; true once the old default Back+Start was moved to LB+X. Leave it: a combo you choose then stays.\r\n"
            "ControllerComboMoved=true\r\n"
            "\r\n"
            "[RelayKeys]\r\n"
            "; For a PrismaUI or Magelight mod that has not registered with DovahMenu and ships no\r\n"
            "; dovahmenu.json: the mod's own open key, which DovahMenu presses when you pick it. <id>=<key>,\r\n"
            "; where <id> is its folder (Data\\PrismaUI\\views\\<id> or Data\\Magelight\\<id>) and the key a name\r\n"
            "; or scancode with modifiers joined by '+': N, F3, Shift+B, Ctrl+Alt+M.\r\n"
            ";DragonbornXP=Shift+B\r\n"
            "\r\n"
            "[HiddenHotkeys]\r\n"
            "; Entries of the Hotkeys section you hid (Right twice, then Enter, on a row). <mod folder>:<control id>=true.\r\n"
            "\r\n"
            "[Pinned]\r\n"
            "; Rows pinned to the top of the list (Right, then Enter, on a row), at most 6, in order:\r\n"
            "; mod:<id>=1 or hotkey:<mod folder>:<control id>=2.\r\n"
            "\r\n"
            "[HiddenMods]\r\n"
            "; Mods hidden from the list (Right twice, then Enter, on a mod). <id>=true.\r\n"
            "\r\n"
            "[CustomHotkeys]\r\n"
            "; Any mod's key, added to the Hotkeys section: <Group>:<Label>=<Key>, with modifiers joined by '+'.\r\n"
            ";Photo Mode:Toggle photo mode=F12\r\n"
            ";Compass:Toggle the compass=Shift+X\r\n"
            "\r\n"
            "[Debug]\r\n"
            "; true: run the in-game self-test once, 5 seconds after the next save load or new game, then set\r\n"
            "; this back to false. It opens every mod in the list in turn: use a save you can throw away.\r\n"
            "SelfTest=false\r\n";

        // DHUB-214: DovahHub-Menu.ini beside DovahHub.ini (FeatureHost copies DovahMenu.ini there once and sets it here)
        std::filesystem::path g_iniPath;

        std::filesystem::path IniPath()
        {
            return g_iniPath.empty() ? DataPath() / L"SKSE" / L"Plugins" / L"DovahHub-Menu.ini" : g_iniPath;
        }

        // The list's locales, beside its page in DovahHub's views (web/menu)
        std::filesystem::path Locales()
        {
            return DataPath() / L"PrismaUI" / L"views" / L"DovahHub" / L"menu" / L"locales";
        }

        std::string ReadFile(const std::filesystem::path& a_path)
        {
            std::ifstream in(a_path, std::ios::binary);
            if (!in) {
                return {};
            }
            std::ostringstream out;
            out << in.rdbuf();
            return out.str();
        }

        // DHUB-253: Chronicle's settings file, where its pad opener is ("" without Chronicle). Chronicle refuses one over 64 KB.
        std::string ReadChronicleSettings()
        {
            const auto path = DataPath() / L"SKSE" / L"Plugins" / L"Chronicle.json";
            std::error_code error;
            const auto size = std::filesystem::file_size(path, error);
            return error || size > 65536 ? std::string() : ReadFile(path);
        }

        // The game's own language (sLanguage), as a catalogue code.
        std::string GameLocale()
        {
            std::string gameLanguage;
            if (auto* gameIni = RE::INISettingCollection::GetSingleton()) {
                if (auto* setting = gameIni->GetSetting("sLanguage:General"); setting && setting->GetString()) {
                    gameLanguage = setting->GetString();
                }
            }
            return DovahMenu::Core::Locale::FromGame(gameLanguage);
        }

        // DovahHub's language when it gave one, else the game's sLanguage.
        std::string PickLocale()
        {
            if (DovahMenu::Core::Locale::Known(g_hubLanguage)) {
                return g_hubLanguage;
            }
            return GameLocale();
        }

        void LoadCatalogue(const std::string& a_locale)
        {
            const auto locales = Locales();
            g_english = Json::Parse(kDovahMenuEnglish).value_or(Json{});
            if (const auto english = Json::Parse(ReadFile(locales / "en.json")); english && english->isObject()) {
                for (const auto& [key, value] : english->asObject()) {
                    if (value.isString() && !value.asString().empty()) {
                        g_english.asObject()[key] = value;
                    }
                }
            }
            g_selected = Json::Parse(ReadFile(locales / (a_locale + ".json"))).value_or(Json{});
        }

        // Rewrite one line of DovahHub-Menu.ini, keeping the rest of the file.
        bool WriteValue(std::string_view a_section, std::string_view a_key, std::string_view a_value)
        {
            const auto path = IniPath();
            std::string text = ReadFile(path);
            if (text.empty()) {
                text = kDefaultIni;
            }
            std::error_code error;
            std::filesystem::create_directories(path.parent_path(), error);
            if (!DovahMenu::Core::AtomicWrite(path, DovahMenu::Core::Ini::SetValue(text, a_section, a_key, a_value))) {
                logger::error("DovahMenu: could not write {}", ::dovah::PathText(path));
                return false;
            }
            logger::info("DovahMenu: saved {}={} in {}", a_key, a_value, ::dovah::PathText(path));
            return true;
        }
    }

    std::filesystem::path GamePath()
    {
        wchar_t exe[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        return std::filesystem::path(exe).parent_path();
    }

    void SetIniPath(std::filesystem::path a_path)
    {
        g_iniPath = std::move(a_path);
    }

    std::filesystem::path DataPath()
    {
        return GamePath() / L"Data";
    }

    void Load()
    {
        Values values;
        const auto path = IniPath();
        std::string text = ReadFile(path);
        if (text.empty()) {
            // First run (or the file was deleted): write the defaults so the player has something to edit.
            std::error_code error;
            std::filesystem::create_directories(path.parent_path(), error);
            if (DovahMenu::Core::AtomicWrite(path, kDefaultIni)) {
                logger::info("DovahMenu: created {} with the defaults", ::dovah::PathText(path));
                text = kDefaultIni;
            } else {
                logger::warn("DovahMenu: could not create {}; using the defaults", ::dovah::PathText(path));
            }
        }
        // DHUB-253: once per INI, the old default Back+Start (also DovahPad's Start + Back safety switch) becomes LB+X.
        const bool hubLbX = DovahHub::PadChords::g_hubLbX.load();
        if (const auto move = Combo::MoveOffBackStart(text, hubLbX); move.changed || move.kept) {
            if (move.changed && !DovahMenu::Core::AtomicWrite(path, move.text)) {
                logger::warn("DovahMenu: could not write {}; the combo move is used this session and tried again next time", ::dovah::PathText(path));
            }
            if (move.moved) {
                logger::info("DovahMenu: ControllerCombo=Back+Start (the old default, which DovahPad's Start + Back safety switch also uses) "
                             "is now LB+X. Choose Back+Start again in DovahMenu's settings to keep it; it then stays");
            } else if (move.kept) {
                logger::info("DovahMenu: ControllerCombo=Back+Start kept: DovahHub's own controller open chord is LB + X, so it can't move to LB+X");
            }
            text = move.text;
        }
        const auto ini = DovahMenu::Core::Ini::Parse(text);

        const std::string hotkey = ini.getString("General", "Hotkey", "Home");
        if (const auto code = Keys::FromName(hotkey)) {
            if (*code == Keys::kPageUp) {
                logger::warn("DovahMenu: Hotkey=PageUp is Magelight's own toggle key; using Home");
            } else if (*code == Keys::kEscape) {
                logger::warn("DovahMenu: Hotkey=Escape closes menus; using Home");
            } else {
                values.hotkey = *code;
            }
        } else {
            logger::warn("DovahMenu: Hotkey={} is not a key name; using Home", hotkey);
        }
        values.merge.hubKey = values.hotkey;
        values.controllerCombo = Combo::Read(ini);
        if (const auto written = ini.getString("General", "ControllerCombo", Combo::kDefault); written != values.controllerCombo) {
            logger::warn("DovahMenu: ControllerCombo={} is not LB+X, Back+Start, Back+Y or Off; using {}", written, values.controllerCombo);
        }
        if (Combo::Clashes(values.controllerCombo, hubLbX)) {
            // Set by hand in both INIs: one press would open both, so the list's combo is off until another is chosen.
            logger::warn("DovahMenu: ControllerCombo=LB+X is DovahHub's own controller open chord too; the list's combo is off this session. "
                         "Choose another in DovahMenu's settings, or change DovahHub's");
            values.controllerCombo = "Off";
        }
        values.chronicleLbX = Combo::ChronicleOpensOnLbX(ReadChronicleSettings());
        if (values.chronicleLbX && values.controllerCombo == "LB+X") {
            logger::warn("DovahMenu: Chronicle's controller combo is LB+X too (Chronicle.json controller_combo); choose another for one of them");
        }
        DovahHub::PadChords::g_menuLbX = values.controllerCombo == "LB+X";
        if (const auto* relay = ini.section("RelayKeys")) {
            for (const auto& [key, value] : relay->entries) {
                if (const auto chord = Keys::ParseChord(value)) {
                    values.merge.relayKeys[DovahMenu::Core::ToLower(key)] = *chord;
                } else {
                    logger::warn("DovahMenu: [RelayKeys] {}={} is not a key (try \"F3\", \"Shift+B\", \"Ctrl+Alt+M\" or a scancode)", key, value);
                }
            }
        }
        values.selfTest = ini.getBool("Debug", "SelfTest", false);
        // DMN-59, DMN-60, DMN-61: the player's own list.
        {
            auto pins = DovahMenu::Core::Lists::ReadPins(ini);
            values.pinned = std::move(pins.keys);
            values.pinHighest = pins.highest;
            values.hiddenMods = DovahMenu::Core::Lists::ReadHiddenMods(ini);
            std::vector<std::pair<std::string, std::string>> lines;
            if (const auto* custom = ini.section("CustomHotkeys")) {
                lines = custom->entries;
            }
            std::vector<std::string> skipped;
            values.customHotkeys = DovahMenu::Core::Hotkeys::ParseCustom(lines, &skipped);
            for (const auto& line : skipped) {
                logger::warn("DovahMenu: {} (left out)", line);
            }
            if (!values.pinned.empty() || !values.hiddenMods.empty() || !values.customHotkeys.empty()) {
                logger::info("DovahMenu: your list: {} pinned, {} mods hidden, {} custom hotkeys", values.pinned.size(), values.hiddenMods.size(),
                             values.customHotkeys.size());
            }
        }
        if (const auto* hidden = ini.section("HiddenHotkeys")) {
            for (const auto& [key, value] : hidden->entries) {
                if (ini.getBool("HiddenHotkeys", key, false)) {
                    values.hiddenHotkeys.insert(DovahMenu::Core::ToLower(key));
                }
            }
        }
        values.locale = PickLocale();
        LoadCatalogue(values.locale);
        logger::info("DovahMenu: settings loaded: Hotkey={} ControllerCombo={} relay keys={} language={}{}", Keys::ToName(values.hotkey),
                     values.controllerCombo, values.merge.relayKeys.size(), values.locale,
                     values.selfTest ? "; SelfTest=true: the self-test runs once, 5 s after the next load" : "");
        g_values = std::move(values);
    }

    const Values& Get()
    {
        return g_values;
    }

    bool SetLanguage(std::string_view a_code)
    {
        g_hubLanguage = std::string(a_code);
        const auto locale = PickLocale();
        if (locale == g_values.locale) {
            return false;
        }
        g_values.locale = locale;
        LoadCatalogue(locale);
        logger::info("DovahMenu: language {} (following {})", locale, g_hubLanguage.empty() ? "the game" : "DovahHub");
        return true;
    }

    std::string GameText(std::string_view a_key)
    {
        // Loaded once: the game's language doesn't change while it runs.
        static const Json catalogue = Json::Parse(ReadFile(Locales() / (GameLocale() + ".json"))).value_or(Json{});
        return DovahMenu::Core::Locale::Text(g_english, catalogue, a_key);
    }

    void ClearSelfTest()
    {
        g_values.selfTest = false;
        WriteValue("Debug", "SelfTest", "false");
    }

    std::string GameLanguageName()
    {
        std::string language;
        if (auto* gameIni = RE::INISettingCollection::GetSingleton()) {
            if (auto* setting = gameIni->GetSetting("sLanguage:General"); setting && setting->GetString()) {
                language = setting->GetString();
            }
        }
        for (auto& c : language) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        return language.empty() ? std::string("ENGLISH") : language;
    }

    bool SetHotkeyHidden(std::string_view a_id, bool a_hidden)
    {
        const auto key = DovahMenu::Core::ToLower(a_id);
        if (a_id.empty() || a_id.find_first_of("=;#[]\r\n") != std::string_view::npos) {
            return false;
        }
        if (!WriteValue("HiddenHotkeys", a_id, a_hidden ? "true" : "")) {
            return false;
        }
        if (a_hidden) {
            g_values.hiddenHotkeys.insert(key);
        } else {
            g_values.hiddenHotkeys.erase(key);
        }
        return true;
    }

    PinResult SetPinned(std::string_view a_key, bool a_pinned)
    {
        const auto key = DovahMenu::Core::ToLower(a_key);
        if (!DovahMenu::Core::Lists::ValidPinKey(key)) {
            return PinResult::NotSaved;
        }
        auto& pinned = g_values.pinned;
        const bool was = std::ranges::find(pinned, key) != pinned.end();
        if (was == a_pinned) {
            return PinResult::Saved;
        }
        if (a_pinned && pinned.size() >= DovahMenu::Core::Lists::kMaxPins) {
            return PinResult::Full;
        }
        const long order = g_values.pinHighest + 1;
        if (!WriteValue("Pinned", key, a_pinned ? std::to_string(order) : std::string())) {
            return PinResult::NotSaved;
        }
        if (a_pinned) {
            pinned.push_back(key);
            g_values.pinHighest = order;
        } else {
            std::erase(pinned, key);
        }
        return PinResult::Saved;
    }

    bool SetModHidden(std::string_view a_id, bool a_hidden)
    {
        const auto key = DovahMenu::Core::ToLower(a_id);
        if (a_id.empty() || a_id.find_first_of("=;#[]\r\n") != std::string_view::npos) {
            return false;
        }
        if (!WriteValue("HiddenMods", a_id, a_hidden ? "true" : "")) {
            return false;
        }
        if (a_hidden) {
            g_values.hiddenMods.insert(key);
            SetPinned(DovahMenu::Core::Lists::PinKey("mod", a_id), false);
        } else {
            g_values.hiddenMods.erase(key);
        }
        return true;
    }

    std::string Text(std::string_view a_key) { return DovahMenu::Core::Locale::Text(g_english, g_selected, a_key); }

    Json Snapshot()
    {
        return Json::Object{ { "hotkey", Keys::ToName(g_values.hotkey) }, { "controllerCombo", g_values.controllerCombo } };
    }

    Json Apply(std::string_view a_key, const Json& a_value)
    {
        const auto failure = [](std::string_view code) { return Json(Json::Object{ { "ok", false }, { "code", code }, { "error", Text(code) } }); };
        const auto old = Get();
        auto keyCode = old.hotkey;
        std::string iniKey, value;
        if (a_key == "hotkey") {
            const auto code = a_value.isString() ? Keys::FromName(a_value.asString()) : std::nullopt;
            if (!code || *code == Keys::kEscape || *code == Keys::kPageUp || *code == 0xDB || *code == 0xDC) {
                return failure("error.key");
            }
            keyCode = *code;
            iniKey = "Hotkey";
            value = Keys::ToName(keyCode);
        } else if (a_key == "controllerCombo") {
            if (!a_value.isString() || !Combo::Known(a_value.asString())) {
                return failure("error.value");
            }
            if (Combo::Clashes(a_value.asString(), DovahHub::PadChords::g_hubLbX.load())) {
                // DHUB-253: DovahHub's own controller open chord is LB + X: one press would open both.
                logger::warn("DovahMenu: LB+X refused: it is DovahHub's own controller open chord");
                return failure("error.comboClash");
            }
            iniKey = "ControllerCombo";
            value = a_value.asString();
        } else {
            return failure("error.value");
        }
        const bool changesBinding = a_key == "hotkey";
        std::string why;
        const auto result = DovahMenu::Core::CommitSetting(
            [&]() { return !changesBinding || Hub::Rebind(keyCode, &why); },
            [&]() { return WriteValue("General", iniKey, value); },
            [&]() { return !changesBinding || Hub::Rebind(old.hotkey, &why); });
        if (result != DovahMenu::Core::CommitResult::Saved) {
            logger::warn("DovahMenu: setting transaction failed: {}", why);
            return failure(why.starts_with("rollback:") || result == DovahMenu::Core::CommitResult::RollbackFailed ? "error.rollback" :
                           result == DovahMenu::Core::CommitResult::BindFailed ? "error.bind" : "error.write");
        }
        Load();  // keeps DovahHub's language
        // DMN-51: this runs inside DovahHub's onRequest, which must not call back into DovahHub: the page and
        // DovahHub's settings block are refreshed at the next frame, as a language change is.
        GameThread::Queue("a saved setting", [] {
            Hub::Refresh();
            HubLink::Refresh();
        });
        return Json::Object{ { "ok", true }, { "code", "saved" } };
    }
}
