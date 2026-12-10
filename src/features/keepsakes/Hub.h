#pragma once

#include <functional>

#include "api/DovahHub_API.h"
#include "core/Json.h"
#include "core/Settings.h"

// Keepsakes as a DovahHub module (DovahHub_API.h): the "keepsakes" tab under Integrations, its settings in DovahHub's
// Settings, and the page's requests. Also owns DovahHubKeepsakes.ini.
namespace keepsakes::hub
{
    // DHUB-217: the settings file, DovahHub-Keepsakes.ini beside DovahHub.ini; before LoadSettings
    void SetIniPath(const std::filesystem::path& a_path);
    // kPostLoad, when Keepsakes runs: read the INI, and write it back so a first run (or an older file) gets every key
    // with its note
    void LoadSettings();

    // kDataLoaded: find DovahHub, register the module and add the settings. Logs the outcome either way.
    void Install();

    // the settings as they stand; any thread
    Settings Current();

    // DovahHubKeepsakes.ini [Debug] bSelfTest back to 0, after the run it started (game thread)
    void ClearSelfTestFlag();

    // A page's rows for the tab ("trophies", "posters", "letters"): a JSON array of
    // {"id","title","meta","lines":[...],"picture"} with every word already in the shown language. Game thread.
    void SetItems(std::string_view a_page, std::function<json::Value()> a_items);

    // DKS-55: more of a page's data beside its rows ("letters": its threads), added to the page's object. Game thread.
    void SetPageExtras(std::string_view a_page, std::function<void(json::Value&)> a_add);

    // a request of the page's own ("tearDown", "mount"...): the reply's JSON, or nullopt for {}. Game thread.
    void OnRequest(std::string_view a_request, std::function<std::optional<std::string>(const json::Value&)> a_handler);

    // A block of rows on one of DovahHub's own tabs ("bestiary", "people", "companions", "character"): added when DovahHub
    // is found (and again in a new language), titled with the catalogue key a_title. a_rows answers DovahHub's
    // "section" request ({"tab","actor",...}) with [{"label","value"}] in the shown language. Register before Install.
    void OnSection(std::string_view a_tab, std::string_view a_title, std::function<json::Value(const json::Value&)> a_rows);

    // DovahHub opens on the tab, showing that page and item (a keepsake being read, a trophy activated). Without
    // DovahHub (DKS-30), a corner notice says it would open there, so nothing happens silently.
    void Open(std::string_view a_page, std::string_view a_item);

    // DovahHub is running and took the Keepsakes module: the tab and the page's actions can be used (DKS-30)
    bool Available();

    // game thread: the player changed a setting (before, after)
    void OnSettingsChanged(std::function<void(const Settings&, const Settings&)> a_listener);

    // DovahHub's interface and our module id; nullptr / 0 when DovahHub isn't installed or refused us
    const DOVAHHUB_API::DovahHubApi1* Api();
    DOVAHHUB_API::ModuleId            Module();

    // the page should ask again ("state"): something it shows changed. Any thread.
    void Refresh();

    // another save is loading or a new game started: the page drops the last one's rows and selections (SAVE-LEAK)
    void ForgetSave();
}
