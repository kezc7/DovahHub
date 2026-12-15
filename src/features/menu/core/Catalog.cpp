#include "features/menu/core/Catalog.h"

#include "features/menu/core/Hotkeys.h"
#include "features/menu/core/Keys.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>

namespace DovahMenu::Core
{
    namespace
    {
        std::string ReadFile(const std::filesystem::path& a_path, std::size_t a_maxBytes = 1 << 20)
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

        bool EqualsIgnoreCase(std::string_view a_lhs, std::string_view a_rhs)
        {
            return ToLower(a_lhs) == ToLower(a_rhs);
        }

        // A key as written in a manifest or dovahmenu.json ("hotkey"): its text, and the chord to press when
        // DovahMenu understands it.
        void ReadHotkey(const Json& a_object, std::string& a_text, Keys::Chord& a_chord)
        {
            const std::string raw = a_object.text("hotkey");
            if (raw.empty()) {
                return;
            }
            if (const auto chord = Keys::ParseChord(raw)) {
                a_chord = *chord;
                a_text = Keys::ChordName(*chord);
            } else {
                a_text = raw;
            }
        }

        // "name" in a dovahmenu.json: a plain string, or an object of language code to text. For an object,
        // a_plain becomes its "en" text (case ignored) when it has one, and every non-empty string member goes
        // into a_byLanguage.
        void ReadName(const Json& a_object, std::string& a_plain, std::map<std::string, std::string>& a_byLanguage)
        {
            const Json& value = a_object["name"];
            if (!value.isObject()) {
                a_plain = a_object.text("name", a_plain);
                return;
            }
            for (const auto& [code, text] : value.asObject()) {
                if (!text.isString() || text.asString().empty() || code.empty() || code.size() > 16) {
                    continue;
                }
                a_byLanguage[code] = text.asString();
                if (EqualsIgnoreCase(code, "en")) {
                    a_plain = text.asString();
                }
            }
        }

        // A folder entry: named by its dovahmenu.json (or the folder), opened by the key the file gives (or a
        // [RelayKeys] line, applied in Merge). nullopt when the file hides it.
        std::optional<Entry> FolderEntry(const std::filesystem::path& a_folder, const std::string& a_where, std::vector<std::string>* a_log,
                                         std::vector<std::string>* a_skipped)
        {
            Entry entry;
            entry.source = Source::Folder;
            entry.where = a_where.starts_with("Magelight") ? "Magelight folder" : "PrismaUI view";
            entry.id = a_folder.filename().string();
            entry.name = entry.id;
            entry.modId = entry.id;
            std::error_code error;
            const auto metaPath = a_folder / "dovahmenu.json";
            if (!std::filesystem::is_regular_file(metaPath, error)) {
                return entry;
            }
            std::string parseError;
            const auto meta = Json::Parse(ReadFile(metaPath), &parseError);
            if (!meta || !meta->isObject()) {
                if (a_log) {
                    a_log->push_back(a_where + entry.id + "/dovahmenu.json: " + (parseError.empty() ? "not a JSON object" : parseError));
                }
                return entry;
            }
            if ((*meta)["hidden"].asBool(false)) {
                if (a_skipped) {
                    a_skipped->push_back(std::format("{} {}: its dovahmenu.json says hidden", entry.where, entry.id));
                }
                return std::nullopt;
            }
            ReadName(*meta, entry.name, entry.names);
            ReadHotkey(*meta, entry.hotkey, entry.relay);
            if (!entry.relay.empty()) {
                entry.method = OpenMethod::RelayKey;
            }
            return entry;
        }
    }

    std::string ToLower(std::string_view a_text)
    {
        std::string out(a_text);
        for (auto& c : out) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
        return out;
    }

    bool IsSlug(std::string_view a_text, std::size_t a_maxLength)
    {
        if (a_text.empty() || a_text.size() > a_maxLength) {
            return false;
        }
        return std::all_of(a_text.begin(), a_text.end(), [](unsigned char c) {
            return std::isalnum(c) || c == '_' || c == '.' || c == '-';
        });
    }

    const char* MethodName(OpenMethod a_method)
    {
        switch (a_method) {
        case OpenMethod::Callback: return "callback";
        case OpenMethod::MagelightUIMode: return "magelight-uimode";
        case OpenMethod::MagelightToggleVisible: return "magelight-toggle";
        case OpenMethod::RelayKey: return "relay";
        case OpenMethod::PapyrusRoute: return "papyrus-route";
        case OpenMethod::MagelightListed: return "magelight-list";
        default: return "none";
        }
    }

    namespace
    {
        std::vector<Route>& ActiveRoutes()
        {
            static std::vector<Route> routes = BuiltInRoutes();
            return routes;
        }
    }

    const std::vector<Route>& KnownRoutes() { return ActiveRoutes(); }
    void UseRoutes(std::vector<Route> a_routes) { ActiveRoutes() = std::move(a_routes); }

    const std::vector<Route>& BuiltInRoutes()
    {
        // Devotion (PDV_MCM.OnKeyDown):
        // - its "Open Devotion panel" key runs PDV_Manager.PushDevotionPanel(True); PDV_PrismaBridge.OpenDevotionPanel().
        //   PDV_Manager is the PDV__ManagerQuest on Devotion.esp's quest 00C325, the form its MCM falls back to.
        // - its Book of Days key, when the journal isn't showing, sets "PDV.Diegetic.Journal.Open" and sends the
        //   journal; PDV_MCM.OpenBookOfDaysFromMcm() (its MCM's "Open Book of Days") does those same steps. PDV_MCM is
        //   the script on quest 03AFBE. The journal is an overlay, not a menu: IsJournalVisible() says it's up, and
        //   PDV_Manager.ClosePrismaJournal() is what its key does to close it.
        // Become High King of Skyrim's Crown's Ledger (DMN-36): BHKSCrownsLedgerQuest, on BecomeKingofSkyrimTNG.esp's
        // quest 000D64 (AABecomeKingSkyrim), has no open function. Its Setup() creates the Magelight view
        // BHKSCrownsLedger/ledger-v3 and binds its OpenKey property (Home unless changed in its MCM, which calls
        // ChangeLedgerKey) with Magelight.BindHotkey, action 1: toggle UI mode. So DovahMenu presses that key.
        static const std::vector<Route> routes{
            Route{ "Devotion", "Devotion.esp",
                   { RouteEntry{ "Devotion", "Devotion",
                                 { PapyrusCall{ 0x00C325, "PDV__ManagerQuest", "PushDevotionPanel", true, true },
                                   PapyrusCall{ 0, "PDV_PrismaBridge", "OpenDevotionPanel", false, false, true } },
                                 {}, {}, "the calls Devotion's own panel key makes" },
                     RouteEntry{ "Devotion.BookOfDays", "Devotion: Book of Days",
                                 { PapyrusCall{ 0x03AFBE, "PDV_MCM", "OpenBookOfDaysFromMcm" } },
                                 { PapyrusCall{ 0, "PDV_PrismaBridge", "IsJournalVisible" } },
                                 { PapyrusCall{ 0x00C325, "PDV__ManagerQuest", "ClosePrismaJournal" } },
                                 "the call Devotion's MCM makes for \"Open Book of Days\", the same steps as its journal key" } } },
            Route{ "BHKSCrownsLedger", "BecomeKingofSkyrimTNG.esp",
                   { RouteEntry{ "BHKSCrownsLedger", "Crown's Ledger", {}, {}, {},
                                 "Become High King of Skyrim has no open function for its ledger, so its own key",
                                 PropertyRead{ 0x000D64, "BHKSCrownsLedgerQuest", "OpenKey" }, "BHKSCrownsLedger", "ledger-v3",
                                 "High King's ledger setup (BHKSCrownsLedgerQuest.Setup) binds that key with Magelight.BindHotkey only after its "
                                 "Magelight.RegisterListener calls, and on Magelight 1.8.0 and 1.9.0 RegisterListener \"bhksMarch\" never "
                                 "returns, so the key may not be bound; that needs a fix in High King or Magelight" } } },
        };
        return routes;
    }

    const Route* FindRoute(std::string_view a_folder)
    {
        for (const auto& route : KnownRoutes()) {
            if (EqualsIgnoreCase(route.id, a_folder)) {
                return &route;
            }
        }
        return nullptr;
    }

    const RouteEntry* FindRouteEntry(std::string_view a_entryId, const Route** a_route)
    {
        for (const auto& route : KnownRoutes()) {
            for (const auto& entry : route.entries) {
                if (EqualsIgnoreCase(entry.id, a_entryId)) {
                    if (a_route) {
                        *a_route = &route;
                    }
                    return &entry;
                }
            }
        }
        return nullptr;
    }

    bool CheckedByLauncher(const Entry& a_entry)
    {
        if (a_entry.method == OpenMethod::MagelightToggleVisible) {
            return true;
        }
        const auto* routeEntry = a_entry.method == OpenMethod::PapyrusRoute ? FindRouteEntry(a_entry.route) : nullptr;
        return routeEntry && (!routeEntry->showing.empty() || !routeEntry->viewName.empty());
    }

    std::string RouteSummary(const std::vector<Entry>& a_listed)
    {
        std::string out;
        for (const auto& route : KnownRoutes()) {
            std::string entries;
            for (const auto& routeEntry : route.entries) {
                const auto listed = std::ranges::find_if(a_listed, [&](const Entry& e) {
                    return e.method == OpenMethod::PapyrusRoute && EqualsIgnoreCase(e.route, routeEntry.id);
                });
                if (listed == a_listed.end()) {
                    continue;
                }
                std::string calls;
                for (const auto& call : routeEntry.open) {
                    calls += (calls.empty() ? "" : " then ") + call.script + "." + call.function;
                }
                if (!routeEntry.key.property.empty()) {
                    calls += (calls.empty() ? "" : " then ") + std::format("the key in {}.{}", routeEntry.key.script, routeEntry.key.property);
                }
                if (!routeEntry.viewName.empty()) {
                    calls += std::format(" (Magelight view {}/{})", routeEntry.viewMod, routeEntry.viewName);
                }
                entries += std::format("{}{} = {}", entries.empty() ? "" : "; ", routeEntry.name, calls);
            }
            if (!entries.empty()) {
                out += std::format("{}{} ({}): {}", out.empty() ? "" : " | ", route.id, route.plugin, entries);
            }
        }
        return out;
    }

    std::vector<std::pair<std::string, std::string>> RouteAbsences(const std::vector<Entry>& a_listed, const std::vector<std::string>& a_folders,
                                                                   const std::vector<std::string>& a_loadedRoutes)
    {
        std::vector<std::pair<std::string, std::string>> out;
        for (const auto& route : KnownRoutes()) {
            const bool installed = std::ranges::any_of(a_folders, [&](const std::string& f) { return EqualsIgnoreCase(f, route.id); });
            const bool loaded = std::ranges::find(a_loadedRoutes, ToLower(route.id)) != a_loadedRoutes.end();
            for (const auto& routeEntry : route.entries) {
                const bool listed = std::ranges::any_of(a_listed, [&](const Entry& e) {
                    return e.method == OpenMethod::PapyrusRoute && EqualsIgnoreCase(e.route, routeEntry.id);
                });
                if (listed) {
                    continue;
                }
                const std::string why = !installed ? std::format("{} isn't installed (no PrismaUI view or Magelight folder named {})", route.id, route.id) :
                                        !loaded    ? std::format("{} isn't loaded", route.plugin) :
                                                     std::format("{} is listed another way (its own registration or a dovahmenu.json)", route.id);
                out.emplace_back(routeEntry.id, why);
            }
        }
        return out;
    }

    std::vector<Entry> ScanMagelight(const std::filesystem::path& a_magelightDir, std::vector<std::string>* a_log,
                                     std::vector<std::string>* a_skipped)
    {
        std::vector<Entry> entries;
        std::error_code error;
        if (!std::filesystem::is_directory(a_magelightDir, error)) {
            return entries;
        }
        for (const auto& folder : std::filesystem::directory_iterator(a_magelightDir, error)) {
            if (!folder.is_directory(error)) {
                continue;
            }
            const std::string folderName = folder.path().filename().string();
            const auto manifestPath = folder.path() / "manifest.json";
            if (!std::filesystem::is_regular_file(manifestPath, error)) {
                if (auto entry = FolderEntry(folder.path(), "Magelight/", a_log, a_skipped)) {
                    entries.push_back(std::move(*entry));
                }
                continue;
            }
            std::string parseError;
            const auto manifest = Json::Parse(ReadFile(manifestPath), &parseError);
            if (!manifest || !manifest->isObject()) {
                if (a_log) {
                    a_log->push_back("Magelight/" + folderName + "/manifest.json: " + (parseError.empty() ? "not a JSON object" : parseError));
                }
                continue;
            }
            Entry entry;
            entry.source = Source::MagelightManifest;
            entry.where = "Magelight folder";
            // The folder is the identity (Magelight 0.30+); a modId that disagrees is ignored, as the host does.
            entry.id = folderName;
            entry.modId = folderName;
            entry.name = manifest->text("name", folderName);

            // The view to open: a panel/popup view (UI mode), one with a hotkey first; else a HUD view to toggle.
            struct Candidate
            {
                std::string name;
                bool uiMode;
                std::string hotkey;
                Keys::Chord chord;
                bool pauses;
                bool listed = false;  // DMN-68: the manifest's "launcher" key puts it on Magelight 1.11's own mod list
            };
            std::vector<Candidate> candidates;
            if (const Json& views = (*manifest)["views"]; views.isObject()) {
                for (const auto& [viewName, view] : views.asObject()) {
                    if (!view.isObject()) {
                        continue;
                    }
                    const bool hud = ToLower(view.text("layer", "panel")) == "hud" || view["clickThrough"].asBool(false);
                    Candidate c{ viewName, !hud, {}, {}, view["hotkeyPause"].asBool(false) };
                    const Json& launcher = view["launcher"];
                    c.listed = launcher.isObject() || launcher.asBool(false);
                    ReadHotkey(view, c.hotkey, c.chord);
                    candidates.push_back(std::move(c));
                }
            }
            std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
                if (a.uiMode != b.uiMode) {
                    return a.uiMode;
                }
                return !a.hotkey.empty() && b.hotkey.empty();
            });
            if (candidates.empty()) {
                if (a_log) {
                    a_log->push_back("Magelight/" + folderName + ": no views in manifest.json");
                }
                continue;
            }
            const auto& pick = candidates.front();
            entry.viewName = pick.name;
            entry.hotkey = pick.hotkey;
            entry.relay = pick.chord;
            entry.viewPauses = pick.pauses;
            entry.method = pick.uiMode ? OpenMethod::MagelightUIMode : OpenMethod::MagelightToggleVisible;
            // DMN-68 (DHUB-214): a page with no key of its own, only an entry in Magelight 1.11's mod list. Magelight
            // gives other plugins no call that opens another mod's view, and there is no key to press for it, so the
            // list shows it as a row that says to open it from Magelight's list (PageUp). A [RelayKeys] line still
            // gives it a key to press (Merge).
            if (pick.uiMode && pick.hotkey.empty() && pick.listed) {
                entry.method = OpenMethod::MagelightListed;
                if (a_log) {
                    a_log->push_back(std::format("Magelight folder {}: its view \"{}\" has no key, only an entry in Magelight's own mod list; "
                                                 "listed as opening from there (PageUp)", folderName, pick.name));
                }
            }
            entries.push_back(std::move(entry));
        }
        return entries;
    }

    std::vector<Entry> ScanPrisma(const std::filesystem::path& a_viewsDir, std::vector<std::string>* a_log,
                                  std::vector<std::string>* a_skipped)
    {
        std::vector<Entry> entries;
        std::error_code error;
        if (!std::filesystem::is_directory(a_viewsDir, error)) {
            return entries;
        }
        for (const auto& folder : std::filesystem::directory_iterator(a_viewsDir, error)) {
            if (folder.is_directory(error)) {
                if (auto entry = FolderEntry(folder.path(), "PrismaUI/views/", a_log, a_skipped)) {
                    entries.push_back(std::move(*entry));
                }
            }
        }
        return entries;
    }

    std::vector<Entry> Merge(std::vector<Entry> a_registered, std::vector<Entry> a_magelight, std::vector<Entry> a_prisma,
                             const MergeOptions& a_options, std::vector<std::string>* a_skipped)
    {
        // DMN-33: the key refused for a folder, by lower id, for the reason it's left out.
        std::map<std::string, std::string> refused;
        std::vector<Entry> result;
        std::map<std::string, std::size_t> byId;  // lower id -> index in result

        const auto add = [&](Entry&& a_entry) {
            const std::string key = ToLower(a_entry.id);
            if (key.empty() || EqualsIgnoreCase(a_entry.id, a_options.selfId)) {
                return;
            }
            if (const auto it = byId.find(key); it != byId.end()) {
                // A registered entry is already there: borrow the scan's name and key where the plugin gave none.
                Entry& existing = result[it->second];
                if (existing.source == Source::Registered) {
                    if (existing.name.empty() || existing.name == existing.id) {
                        existing.name = a_entry.name;
                        existing.names = a_entry.names;
                    }
                    if (existing.hotkey.empty()) {
                        existing.hotkey = a_entry.hotkey;
                    }
                } else if (existing.method == OpenMethod::None && a_entry.method != OpenMethod::None) {
                    // DMN-54: a folder DovahMenu can't open doesn't hide a later one of the same id that it can.
                    existing = std::move(a_entry);
                }
                return;  // otherwise the first one wins (a mod on both frameworks)
            }
            byId[key] = result.size();
            result.push_back(std::move(a_entry));
        };

        for (auto& entry : a_registered) {
            entry.source = Source::Registered;
            entry.method = OpenMethod::Callback;
            if (entry.name.empty()) {
                entry.name = entry.id;
            }
            add(std::move(entry));
        }
        for (auto& entry : a_magelight) {
            add(std::move(entry));
        }
        for (auto& entry : a_prisma) {
            add(std::move(entry));
        }

        for (auto& entry : result) {
            if (entry.source == Source::Registered) {
                continue;
            }
            // A [RelayKeys] line wins over what the scan found.
            const auto scannedMethod = entry.method;
            const auto scannedHotkey = entry.hotkey;
            if (const auto relay = a_options.relayKeys.find(ToLower(entry.id)); relay != a_options.relayKeys.end() && !relay->second.empty()) {
                entry.relay = relay->second;
                entry.method = OpenMethod::RelayKey;
                entry.hotkey = Keys::ChordName(relay->second);
            }
            if (!entry.relay.empty() && !RelayAllowed(entry.relay, a_options.hubKey)) {
                refused[ToLower(entry.id)] = Keys::ChordName(entry.relay);
                entry.relay = {};
                if (entry.method == OpenMethod::RelayKey) {
                    // DMN-54: a refused line over a Magelight manifest leaves Magelight's own way to open it (DHUB-214: or
                    // the row that says it opens from Magelight's list).
                    const bool manifest = scannedMethod == OpenMethod::MagelightUIMode || scannedMethod == OpenMethod::MagelightToggleVisible ||
                        scannedMethod == OpenMethod::MagelightListed;
                    entry.method = manifest ? scannedMethod : OpenMethod::None;
                    if (manifest) {
                        entry.hotkey = scannedHotkey;
                    }
                }
            }
            // DMN-33: a folder with a known route whose plugin is loaded opens through the mod's own Papyrus calls,
            // with no key; a key it has (a [RelayKeys] line) stays as the fallback. A manifest is Magelight's own
            // way and is left alone.
            if (entry.source == Source::Folder) {
                if (const auto* route = FindRoute(entry.id);
                    route && !route->entries.empty() && std::ranges::find(a_options.routes, ToLower(route->id)) != a_options.routes.end()) {
                    entry.method = OpenMethod::PapyrusRoute;
                    entry.route = route->entries.front().id;
                }
            }
        }

        // Only what DovahMenu can open now. A registered "<parent>.<child>" under a registered parent is a
        // sub-entry (a deep link) and is not listed: the list names mods.
        const auto subEntry = [&](const Entry& a_entry) {
            const auto dot = a_entry.id.find('.');
            if (a_entry.source != Source::Registered || dot == std::string::npos || dot == 0 || dot + 1 == a_entry.id.size()) {
                return false;
            }
            const auto parent = byId.find(ToLower(a_entry.id.substr(0, dot)));
            return parent != byId.end() && result[parent->second].source == Source::Registered;
        };
        std::vector<Entry> listed;
        for (auto& entry : result) {
            if (entry.enabled && entry.method != OpenMethod::None && !subEntry(entry)) {
                // DMN-34: a folder with a route is listed once per screen of the route. The first screen keeps the
                // folder's id and its [RelayKeys] fallback; the others take a [RelayKeys] line under their own id.
                const auto* route = entry.method == OpenMethod::PapyrusRoute ? FindRoute(entry.id) : nullptr;
                if (route) {
                    for (const auto& routeEntry : route->entries) {
                        Entry screen = entry;
                        screen.route = routeEntry.id;
                        // DMN-36: a folder named only by its id (no manifest name, no dovahmenu.json) takes the route's name.
                        if (EqualsIgnoreCase(screen.name, entry.id) && screen.names.empty()) {
                            screen.name = routeEntry.name;
                        }
                        if (!EqualsIgnoreCase(routeEntry.id, entry.id)) {
                            screen.id = routeEntry.id;
                            screen.name = routeEntry.name;
                            screen.names.clear();
                            screen.hotkey.clear();
                            screen.relay = {};
                            if (const auto relay = a_options.relayKeys.find(ToLower(routeEntry.id));
                                relay != a_options.relayKeys.end() && RelayAllowed(relay->second, a_options.hubKey)) {
                                screen.relay = relay->second;
                                screen.hotkey = Keys::ChordName(relay->second);
                            }
                        }
                        listed.push_back(std::move(screen));
                    }
                    continue;
                }
                listed.push_back(std::move(entry));
                continue;
            }
            if (!a_skipped || subEntry(entry)) {
                continue;
            }
            if (!entry.enabled) {
                a_skipped->push_back(std::format("{} (registered): its mod has switched it off for now", entry.id));
            } else if (const auto it = refused.find(ToLower(entry.id)); it != refused.end()) {
                a_skipped->push_back(std::format("{} {}: its key {} is one DovahMenu won't press (Esc, PageUp, the hub's key or a "
                                                 "Windows key); give it another under [RelayKeys] in DovahHub-Menu.ini",
                                                 entry.where, entry.id, it->second));
            } else if (const auto* route = FindRoute(entry.id); route && entry.source == Source::Folder) {
                a_skipped->push_back(std::format("{} {}: DovahMenu can open it directly, but {} isn't loaded", entry.where, entry.id, route->plugin));
            } else {
                a_skipped->push_back(std::format("{} {}: no way to open it (it hasn't registered with DovahMenu, has no key in a "
                                                 "dovahmenu.json and no [RelayKeys] line); add {}=<its open key> under [RelayKeys] "
                                                 "in DovahHub-Menu.ini to list it",
                                                 entry.where, entry.id, entry.id));
            }
        }
        std::stable_sort(listed.begin(), listed.end(), [](const Entry& a, const Entry& b) { return ToLower(a.name) < ToLower(b.name); });
        return listed;
    }

    std::optional<Keys::Chord> KeyOf(const Entry& a_entry)
    {
        if (!a_entry.relay.empty()) {
            return a_entry.relay;
        }
        if (!a_entry.hotkey.empty()) {
            if (auto chord = Keys::ParseChord(a_entry.hotkey); chord && !chord->empty()) {
                return chord;
            }
        }
        return std::nullopt;
    }

    std::string RelayedSummary(const std::vector<Entry>& a_entries, const MergeOptions& a_options)
    {
        std::string out;
        for (const auto& entry : a_entries) {
            if (entry.method != OpenMethod::RelayKey || entry.relay.empty()) {
                continue;
            }
            const bool fromIni = a_options.relayKeys.contains(ToLower(entry.id));
            out += std::format("{}{} ({}, from {})", out.empty() ? "" : ", ", entry.id, Keys::ChordName(entry.relay),
                               fromIni ? "[RelayKeys]" : entry.source == Source::MagelightManifest ? "its manifest" : "its dovahmenu.json");
        }
        return out;
    }

    bool RelayAllowed(const Keys::Chord& a_chord, std::uint32_t a_hubKey)
    {
        const auto reserved = [a_hubKey](std::uint32_t key) {
            return key == Keys::kEscape || key == Keys::kPageUp || (a_hubKey && key == a_hubKey) ||
                   key == 0xDB || key == 0xDC || key == 0xC5 || key == 0xB7;
        };
        return !a_chord.empty() && !reserved(a_chord.key) &&
               std::none_of(a_chord.modifiers.begin(), a_chord.modifiers.end(), reserved);
    }

    std::string RouteKeyProblem(std::int32_t a_code, std::uint32_t a_hubKey)
    {
        if (a_code <= 0) {
            return std::format("no key is bound (it holds {})", a_code);
        }
        const auto code = static_cast<std::uint32_t>(a_code);
        const auto name = Hotkeys::KeyName(code);
        if (a_hubKey && code == a_hubKey) {
            return std::format("its key is {}, which is also DovahMenu's own key, so pressing it would toggle DovahMenu instead; give one "
                               "of them another key (in the mod's own settings, or DovahMenu's)",
                               name);
        }
        if (code == Keys::kPageUp) {
            return "its key is PageUp, Magelight's own key, which DovahMenu won't press";
        }
        if (code == 0xDB || code == 0xDC || code == 0xC5 || code == 0xB7) {
            return std::format("its key is {}, which DovahMenu won't press", name);
        }
        if (const auto why = Hotkeys::WhyNotSendable(code); !why.empty()) {
            return std::format("its key is {}: {}", name, why);
        }
        return {};
    }

    std::string FindKeyOwner(const std::vector<Entry>& a_entries, const Keys::Chord& a_chord, const MergeOptions& a_options)
    {
        if (a_chord.empty()) {
            return {};
        }
        if (a_options.hubKey && Keys::SameKey(a_chord, Keys::Chord{ {}, a_options.hubKey })) {
            return a_options.selfId;
        }
        for (const auto& entry : a_entries) {
            if (const auto key = KeyOf(entry); key && Keys::SameKey(a_chord, *key)) {
                return entry.id;
            }
        }
        return {};
    }

    Json ToJson(const std::vector<Entry>& a_entries)
    {
        Json::Array array;
        array.reserve(a_entries.size());
        for (const auto& entry : a_entries) {
            Json::Object o;
            o["id"] = entry.id;
            o["name"] = entry.name;
            if (entry.method == OpenMethod::MagelightListed) {
                o["opensFrom"] = "pageUp";  // DHUB-214: the row says to open it from Magelight's list
            }
            if (!entry.names.empty()) {
                Json::Object names;
                for (const auto& [code, text] : entry.names) {
                    names[code] = text;
                }
                o["names"] = Json(std::move(names));
            }
            array.push_back(Json(std::move(o)));
        }
        return Json(std::move(array));
    }
}
