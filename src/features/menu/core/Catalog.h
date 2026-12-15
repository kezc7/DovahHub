#pragma once
// The mods DovahMenu can open: the ones plugins registered through DovahMenu_API.h, Magelight mods with a
// manifest.json, PrismaUI or Magelight folders that ship a dovahmenu.json with a key or have a [RelayKeys]
// line in DovahHub-Menu.ini, and folders of a mod with a built-in direct route (KnownRoutes). Nothing else is
// listed; Merge says why for every folder it leaves out.

#include "features/menu/core/Json.h"
#include "features/menu/core/Keys.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace DovahMenu::Core
{
    enum class Source : std::uint8_t
    {
        Registered = 0,         // a plugin called DovahMenu_API Register
        MagelightManifest = 1,  // Data\Magelight\<id>\manifest.json
        Folder = 2,             // Data\PrismaUI\views\<id> or Data\Magelight\<id> with a dovahmenu.json
    };

    // How DovahMenu opens the entry.
    enum class OpenMethod : std::uint8_t
    {
        None = 0,                   // nothing DovahMenu can do: never listed
        Callback = 1,               // the registered plugin's onOpen
        MagelightUIMode = 2,        // Magelight Papyrus FindView + RequestUIMode on a panel/popup view
        MagelightToggleVisible = 3, // Magelight Papyrus FindView + ShowView on a HUD view
        RelayKey = 4,               // DovahMenu presses the mod's own key
        PapyrusRoute = 5,           // DMN-33: DovahMenu makes the mod's own Papyrus calls (KnownRoutes)
        // DMN-68 (DHUB-214): a page with no key, only an entry in Magelight 1.11's own list. Nothing DovahMenu can do
        // opens it, so it is listed as a row that says where it opens (PageUp), and picking it does nothing else.
        MagelightListed = 6,
    };

    // DMN-33: one Papyrus call of a direct route. With a formId, a method call on the script attached to that
    // form of the route's plugin; without, a call to a global function.
    struct PapyrusCall
    {
        std::uint32_t formId = 0;  // local form ID in Route::plugin; 0 = a global function
        std::string script;        // the script (class) name
        std::string function;
        bool boolArgument = false; // passes one Bool (the value of boolValue)
        bool boolValue = false;
        bool decides = false;      // its Bool result says whether the open worked (false = it worked if it ran)
    };

    // DMN-36: an Int property of the script attached to a form of the route's plugin (an auto property's value).
    // Read straight from the script object, without a call, so a script stuck in another function can't hold it up.
    struct PropertyRead
    {
        std::uint32_t formId = 0;  // local form ID in Route::plugin
        std::string script;
        std::string property;
    };

    // DMN-36: why DovahMenu won't press a key a route read from the mod (a DirectInput code), or "" when it can.
    // Not unbound (0 or less), not DovahMenu's own key (a_hubKey: the press would toggle DovahMenu), not PageUp
    // (Magelight's own key), not a Windows key, and nothing Hotkeys::WhyNotSendable refuses.
    std::string RouteKeyProblem(std::int32_t a_code, std::uint32_t a_hubKey);

    // DMN-34: one screen of a mod with a direct route, listed as its own entry.
    struct RouteEntry
    {
        std::string id;                    // the entry's id; the first entry's id is the folder's
        std::string name;                  // the list's name for it
        std::vector<PapyrusCall> open;     // made in order
        // A screen that isn't a game menu (an overlay) can't be seen by DMN-30's menu watch: the launcher asks the
        // mod instead, and the self-test closes it with the mod's own close calls rather than Esc.
        std::vector<PapyrusCall> showing;  // empty, or one Bool call: is the screen up
        std::vector<PapyrusCall> close;    // the self-test's way to close an overlay
        std::string why;                   // where the calls come from, for the log
        // DMN-36: a mod with no open function of its own. After the open calls (if any), DovahMenu reads the key
        // the player bound from this property and presses it the DMN-35 way, once nothing is in front of the game.
        PropertyRead key;
        // DMN-36: the screen is this Magelight view of the mod's. Before the key, Magelight's FindView must find it;
        // after, Magelight's IsVisible is the "showing" check; a close hands back UI mode and hides it.
        std::string viewMod;
        std::string viewName;
        // DMN-36: a known reason, outside DovahMenu, that the screen may not open; the log adds it when it doesn't.
        std::string knownIssue;
    };

    // DMN-33/34: how DovahMenu opens a mod that has no registration and no key, by making the same calls the
    // mod's own keys make. One route per mod folder; each of its entries is listed.
    struct Route
    {
        std::string id;         // the folder it applies to (Data\PrismaUI\views\<id> or Data\Magelight\<id>)
        std::string plugin;     // the route needs this plugin loaded
        std::vector<RouteEntry> entries;
    };

    // The built-in routes. Devotion: its panel (the calls its panel key makes) and its Book of Days journal (the
    // call its MCM's "Open Book of Days" makes, the same steps as its journal key). Become High King of Skyrim's
    // Crown's Ledger (DMN-36: its own key, read from its ledger quest, on its Magelight view).
    // DMN-57: the routes in effect: the built-in ones, with any route files' routes in place of those of the same id.
    const std::vector<Route>& KnownRoutes();
    const std::vector<Route>& BuiltInRoutes();

    // DMN-57: one routes file, {"routes": [...]} (README, "Direct routes in JSON"). A route that breaks a rule is left
    // out, with one line in a_problems naming a_where, the route and the field.
    std::vector<Route> ParseRoutes(std::string_view a_json, std::string_view a_where, std::vector<std::string>* a_problems);
    // a_base with each route of a_extra in place of the one with its id, or added after them. a_log gets one line per
    // route, saying whether it replaced one.
    std::vector<Route> OverrideRoutes(std::vector<Route> a_base, std::vector<Route> a_extra, std::string_view a_where,
                                      std::vector<std::string>* a_log);
    // Every *.json in a_folder, in name order, over the built-in routes; the result becomes the routes in effect. Run
    // once, at data loaded, before anything looks a route up (pointers into the list stay valid after that).
    void LoadRoutes(const std::filesystem::path& a_folder, std::vector<std::string>* a_problems, std::vector<std::string>* a_log);
    // The routes in effect, replaced (tests; LoadRoutes).
    void UseRoutes(std::vector<Route> a_routes);
    const Route* FindRoute(std::string_view a_folder);
    // The entry with that id, and the route it belongs to (a_route), or nullptr.
    const RouteEntry* FindRouteEntry(std::string_view a_entryId, const Route** a_route = nullptr);

    struct Entry
    {
        std::string id;           // slug, unique case-insensitively
        std::string name;         // English, or the plain string the mod gave
        // Per-language names from a dovahmenu.json that gave an object ({"en": ..., "fr": ...}): language
        // code -> text, as the file spelt the code. The page picks the hub's language, else name.
        std::map<std::string, std::string> names;
        std::string hotkey;       // the mod's own key as text ("F11"), for FindKeyOwner; "" when unknown
        Source source = Source::Folder;
        bool enabled = true;      // false = registered but not available now: not listed

        OpenMethod method = OpenMethod::None;
        std::uint32_t callbackEntry = 0;   // Callback: the registry id
        std::string modId;                 // Magelight*: the folder
        std::string viewName;              // Magelight*: the view to open
        bool viewPauses = false;           // Magelight*: the manifest's hotkeyPause
        Keys::Chord relay;                 // RelayKey, and the fallback for Magelight* and PapyrusRoute when Papyrus refuses
        std::string route;                 // PapyrusRoute: the RouteEntry id
        std::string where;                 // scanned entries: "PrismaUI view" or "Magelight folder", for the log
    };

    struct MergeOptions
    {
        std::map<std::string, Keys::Chord> relayKeys;      // lower-case id -> the key to press (DovahHub-Menu.ini)
        std::string selfId = "DovahMenu";                  // never listed
        std::uint32_t hubKey = 0;                          // the hub's own key (a scancode)
        // DMN-33: lower-case ids of the KnownRoutes whose plugin is loaded (the plugin checks at each Rebuild).
        std::vector<std::string> routes;
    };

    // The key that opens an entry as the player presses it: its relay key, else its hotkey when that
    // parses as a key. nullopt when unknown.
    std::optional<Keys::Chord> KeyOf(const Entry& a_entry);

    // Who opens with a_chord: a_options.selfId for the hub's own key, else the first entry whose key is
    // the same (Keys::SameKey), else "".
    std::string FindKeyOwner(const std::vector<Entry>& a_entries, const Keys::Chord& a_chord, const MergeOptions& a_options);

    // A key DovahMenu may press for a mod: not Escape, PageUp, the hub's key or the Windows keys.
    bool RelayAllowed(const Keys::Chord& a_chord, std::uint32_t a_hubKey);

    std::string ToLower(std::string_view a_text);
    bool IsSlug(std::string_view a_text, std::size_t a_maxLength = 64);
    const char* MethodName(OpenMethod a_method);

    // Data\Magelight: a manifest.json says how to open the mod (Magelight's script tier); without one, a
    // dovahmenu.json makes it a folder entry as below. a_log gets one line per problem; a_skipped one line per
    // folder its own dovahmenu.json hides.
    std::vector<Entry> ScanMagelight(const std::filesystem::path& a_magelightDir, std::vector<std::string>* a_log,
                                     std::vector<std::string>* a_skipped = nullptr);

    // Data\PrismaUI\views: one entry per folder, named by its dovahmenu.json (name, key, hidden) or the
    // folder. A folder with no dovahmenu.json key, no [RelayKeys] line and no known route is dropped by Merge.
    std::vector<Entry> ScanPrisma(const std::filesystem::path& a_viewsDir, std::vector<std::string>* a_log,
                                  std::vector<std::string>* a_skipped = nullptr);

    // Registered entries win over scanned ones with the same id (and borrow a missing name); INI relay
    // keys apply to everything unregistered. Only entries DovahMenu can open now are kept: no disabled
    // registrations, no "<parent>.<child>" sub-entries of a registered mod, nothing without a way to
    // open it. Sorted by name, case ignored. A folder with a known route in a_options.routes opens through it
    // (a [RelayKeys] key stays as its fallback). a_skipped (DMN-33) gets one line per scanned folder or
    // disabled registration left out, with the reason and what would list it; registered sub-entries and
    // DovahMenu itself are not mentioned.
    std::vector<Entry> Merge(std::vector<Entry> a_registered, std::vector<Entry> a_magelight, std::vector<Entry> a_prisma,
                             const MergeOptions& a_options, std::vector<std::string>* a_skipped = nullptr);

    // True when the launcher itself checks that the entry's screen came up (a Magelight HUD view, or a route
    // entry with a "showing" call), so no menu is expected (DMN-30's watch and the self-test's Esc don't apply).
    bool CheckedByLauncher(const Entry& a_entry);

    // DMN-34: the listed route entries, by mod, for the load log:
    // "Devotion (Devotion.esp): Devotion = PDV__ManagerQuest.PushDevotionPanel then ...; Book of Days = ...". "" for none.
    std::string RouteSummary(const std::vector<Entry>& a_listed);

    // DMN-34: every known route entry that isn't listed, with why: its folder isn't there (the mod isn't
    // installed), its plugin isn't loaded, or the mod is listed another way. a_folders: the scanned folder
    // ids; a_loadedRoutes: MergeOptions::routes.
    std::vector<std::pair<std::string, std::string>> RouteAbsences(const std::vector<Entry>& a_listed, const std::vector<std::string>& a_folders,
                                                                   const std::vector<std::string>& a_loadedRoutes);

    // DMN-31: the merged entries DovahMenu still opens by pressing a key, for the log:
    // "MiniPets (Shift+B, from its dovahmenu.json), SanguinesTrade (F7, from [RelayKeys])". "" for none.
    std::string RelayedSummary(const std::vector<Entry>& a_entries, const MergeOptions& a_options);

    // {"id", "name", "names"?} per entry: all the page needs.
    Json ToJson(const std::vector<Entry>& a_entries);
}
