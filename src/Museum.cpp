#include "pch.h"
#include "Museum.h"
#include "GameThread.h"
#include "HubView.h"
#include "JsEscape.h"
#include "JsonText.h"
#include "SafeNumber.h"

#include <chrono>
#include <unordered_set>
#include <vector>

// DHUB-195: moved from main.cpp's hub/Museum.inc as it was, into a translation unit of its own. Legacy of the Dragonborn's
// museum markers and the Museum tab.
namespace DovahHub::Museum
{
    // The names this section used in main.cpp.
    using DovahHub::HubView::g_viewApi;
    using DovahHub::HubView::g_view;
    using DovahHub::JsEscape::EscapeJavaScriptString;
    using DovahHub::JsonText::ExtractJsonNumberField;

    // --- Legacy of the Dragonborn museum markers. The Curator's Companion quest script
    // TCC_IconSetScript holds three form lists: dbmNew (needed), dbmFound (found, not displayed)
    // and dbmDisp (on display). Legacy fills them with FormList.AddForm, so most entries live in
    // scriptAddedTempForms. Read-only. ---

    // A copy of DovahHubSettings::museumMarkers, set when the settings load
    // or change (game thread).
    bool g_museumMarkers = false;

    struct MuseumLists
    {
        RE::BGSListForm* needed = nullptr;    // dbmNew
        RE::BGSListForm* found = nullptr;     // dbmFound
        RE::BGSListForm* displayed = nullptr; // dbmDisp
    };

    MuseumLookup g_museumLookup = MuseumLookup::kNotSearched;
    MuseumLists g_museumLists;
    // The last museum send, page by page: the page asks for each next one (and again for one that
    // didn't arrive), since Magelight drops calls sent in the same frame. Game thread.
    std::vector<std::string> g_museumPages;
    std::uint32_t g_museumSend = 0;

    // At kPostLoadGame and kNewGame: search again after the next load, once
    // its scripts are bound.
    void ResetMuseumLists()
    {
        g_museumLookup = MuseumLookup::kNotSearched;
        g_museumLists = {};
        // DHUB-260: the last save's pages are never served after a load; a page asked for by the last send is refused.
        g_museumPages.clear();
        ++g_museumSend;
    }

    RE::BGSListForm* MuseumListProperty(RE::BSScript::Object& script, const char* name)
    {
        const auto* variable = script.GetProperty(name);
        if (!variable || !variable->IsObject()) {
            return nullptr;
        }
        return variable->Unpack<RE::BGSListForm*>();
    }

    std::size_t MuseumListSize(const RE::BGSListForm* list)
    {
        return list->forms.size() + (list->scriptAddedTempForms ? list->scriptAddedTempForms->size() : 0);
    }

    // Once per load, on the game thread: find the quest carrying TCC_IconSetScript and read its
    // three list properties. No hard-coded FormIDs.
    void FindMuseumLists()
    {
        if (g_museumLookup != MuseumLookup::kNotSearched) {
            return;
        }
        g_museumLookup = MuseumLookup::kNotFound;

        const auto started = std::chrono::steady_clock::now();
        const auto elapsedMs = [&started]() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        };
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        auto* dataHandler = RE::TESDataHandler::GetSingleton();
        if (!policy || !dataHandler) {
            logger::warn("DovahHub: museum lists not searched because the script VM or data handler is unavailable");
            return;
        }

        RE::BSTSmartPointer<RE::BSScript::Object> script;
        RE::TESQuest* owner = nullptr;
        for (auto* quest : dataHandler->GetFormArray<RE::TESQuest>()) {
            if (!quest) {
                continue;
            }
            const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
            if (handle == policy->EmptyHandle()) {
                continue;
            }
            if (vm->FindBoundObject(handle, "TCC_IconSetScript", script) && script) {
                owner = quest;
                break;
            }
        }
        if (!owner) {
            logger::info("DovahHub: museum lists not found because no quest has TCC_IconSetScript ({} ms)", elapsedMs());
            return;
        }

        const MuseumLists lists{
            MuseumListProperty(*script, "dbmNew"),
            MuseumListProperty(*script, "dbmFound"),
            MuseumListProperty(*script, "dbmDisp"),
        };
        const char* missing = !lists.needed ? "dbmNew" : !lists.found ? "dbmFound" : !lists.displayed ? "dbmDisp" : nullptr;
        if (missing) {
            logger::warn("DovahHub: museum lists not found because {} on quest {:08X} is missing or not a form list", missing, owner->GetFormID());
            return;
        }

        g_museumLists = lists;
        g_museumLookup = MuseumLookup::kFound;
        logger::info("DovahHub: museum lists found on quest {:08X} in {} ms (needed {}, found {}, displayed {})",
                     owner->GetFormID(), elapsedMs(), MuseumListSize(lists.needed), MuseumListSize(lists.found),
                     MuseumListSize(lists.displayed));
    }

    // FormID -> state map per snapshot; empty when markers are off or the lists weren't found.
    // An item on several lists takes the later state (displayed > found > needed).
    MuseumStates BuildMuseumStates()
    {
        MuseumStates states;
        if (!g_museumMarkers) {
            return states;
        }
        FindMuseumLists();
        if (g_museumLookup != MuseumLookup::kFound) {
            return states;
        }
        const auto add = [&states](const RE::BGSListForm* list, const char* state) {
            for (const auto* form : list->forms) {
                if (form) {
                    states[form->GetFormID()] = state;
                }
            }
            if (list->scriptAddedTempForms) {
                for (const auto id : *list->scriptAddedTempForms) {
                    states[id] = state;
                }
            }
        };
        add(g_museumLists.needed, "needed");
        add(g_museumLists.found, "found");
        add(g_museumLists.displayed, "displayed");
        return states;
    }

    // The row's "museum" value: "needed", "found", "displayed" or null.
    std::string MuseumStateJson(const MuseumStates& states, RE::FormID id)
    {
        const auto it = states.find(id);
        return it != states.end() ? EscapeJavaScriptString(it->second) : "null";
    }

    // --- Museum tab. Everything on Legacy's three lists, sent when the tab opens: on display,
    // carried now, found but elsewhere, and still needed. ---
    const char* MuseumItemType(const RE::TESForm* a_form)
    {
        switch (a_form->GetFormType()) {
        case RE::FormType::Weapon: return "Weapon";
        case RE::FormType::Armor: return "Apparel";
        case RE::FormType::Book: return "Book";
        case RE::FormType::Ingredient: return "Ingredient";
        case RE::FormType::AlchemyItem: return "Potion";
        case RE::FormType::Scroll: return "Scroll";
        case RE::FormType::SoulGem: return "Soul gem";
        case RE::FormType::KeyMaster: return "Key";
        case RE::FormType::Ammo: return "Ammo";
        case RE::FormType::Light: return "Light";
        case RE::FormType::Misc: return "Misc";
        default: return "Item";
        }
    }

    // Forms carry their plugin filename, not a mod title. Keep the filename in the payload but
    // give a readable label for a few bundled files with awkward names.
    std::string_view MuseumSourceName(std::string_view a_plugin)
    {
        struct SourceName
        {
            std::string_view plugin;
            std::string_view name;
        };
        constexpr std::array<SourceName, 6> names{{
            { "Skyrim.esm", "Skyrim" },
            { "Update.esm", "Skyrim Update" },
            { "Dawnguard.esm", "Dawnguard" },
            { "HearthFires.esm", "Hearthfire" },
            { "Dragonborn.esm", "Dragonborn" },
            { "LegacyoftheDragonborn.esm", "Legacy of the Dragonborn" },
        }};
        for (const auto& entry : names) {
            if (a_plugin == entry.plugin) {
                return entry.name;
            }
        }
        if (a_plugin == "ccbgssse001-fish.esm") {
            return "Fishing";
        }
        return {};
    }

    // Legacy's lists include craftable replicas. A replica isn't a findable original, so it's
    // left out of this view (Legacy's lists are untouched).
    bool IsMuseumReplica(std::string_view a_name)
    {
        constexpr std::string_view marker = "(replica)";
        return std::search(a_name.begin(), a_name.end(), marker.begin(), marker.end(),
                           [](unsigned char left, unsigned char right) {
                               return std::tolower(left) == std::tolower(right);
                           }) != a_name.end();
    }

    // A page's script stays under this: Magelight 1.7's page thread dropped the 400-item pages
    // (about 66 KB) without a word, every time.
    constexpr std::size_t kMuseumPageBytes = 24 * 1024;
    Host::View::ViewHandle g_museumView = Host::View::INVALID_VIEW_HANDLE;

    void SendMuseum(Host::View::ViewHandle a_view = Host::View::INVALID_VIEW_HANDLE)
    {
        const auto view = a_view == Host::View::INVALID_VIEW_HANDLE ? g_view : a_view;
        if (!g_viewApi || !g_viewApi->IsValid(view)) {
            return;
        }
        FindMuseumLists();
        if (g_museumLookup != MuseumLookup::kFound) {
            g_viewApi->ExecuteJavaScript(view, "window.dovahhubSetMuseum && window.dovahhubSetMuseum({\"available\":false,\"items\":[]});");
            return;
        }
        const auto started = std::chrono::steady_clock::now();
        MuseumStates states;  // displayed over found, found over needed
        const auto add = [&states](const RE::BGSListForm* a_list, const char* a_state) {
            for (const auto* form : a_list->forms) {
                if (form) {
                    states[form->GetFormID()] = a_state;
                }
            }
            if (a_list->scriptAddedTempForms) {
                for (const auto id : *a_list->scriptAddedTempForms) {
                    states[id] = a_state;
                }
            }
        };
        add(g_museumLists.needed, "needed");
        add(g_museumLists.found, "found");
        add(g_museumLists.displayed, "displayed");

        std::unordered_set<RE::FormID> carried;
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            for (const auto& [object, entry] : player->GetInventory()) {
                if (object && entry.first > 0) {
                    carried.insert(object->GetFormID());
                }
            }
        }

        std::vector<std::string> items;
        items.reserve(states.size());
        std::size_t unnamed = 0, replicas = 0;
        std::array<std::size_t, 4> counts{};  // displayed, carried, found, needed
        for (const auto& [id, state] : states) {
            const auto* form = RE::TESForm::LookupByID(id);
            const char* name = form ? form->GetName() : nullptr;
            if (!form || !name || name[0] == '\0') {
                ++unnamed;
                continue;
            }
            if (IsMuseumReplica(name)) {
                ++replicas;
                continue;
            }
            std::string status = state;
            if (status != "displayed" && carried.contains(id)) {
                status = "carried";
            }
            counts[status == "displayed" ? 0 : status == "carried" ? 1 : status == "found" ? 2 : 3]++;
            const auto* file = form->GetFile(0);
            const std::string plugin = file ? std::string(file->GetFilename()) : std::string();
            const std::string_view namedSource = MuseumSourceName(plugin);
            const std::string source = namedSource.empty() ? plugin : std::string(namedSource);
            items.push_back("{\"id\":\"" + std::format("{:08X}", id) + "\",\"name\":" + EscapeJavaScriptString(name) +
                            ",\"type\":" + EscapeJavaScriptString(MuseumItemType(form)) + ",\"plugin\":" + EscapeJavaScriptString(plugin) +
                            ",\"source\":" + EscapeJavaScriptString(source) +
                            ",\"state\":" + EscapeJavaScriptString(status) + "}");
        }
        // In pages of at most kMuseumPageBytes: Magelight drops a big call without a word. The first
        // page goes now; the page asks for the rest one at a time and keeps the list back until it has
        // them all.
        ++g_museumSend;
        g_museumView = view;
        g_museumPages.clear();
        std::vector<std::pair<std::size_t, std::size_t>> ranges;  // [first, last) of items
        for (std::size_t first = 0, bytes = 0, i = 0; i <= items.size(); ++i) {
            if (i == items.size() || (i > first && bytes + items[i].size() + 1 > kMuseumPageBytes - 160)) {
                ranges.emplace_back(first, i);
                first = i;
                bytes = 0;
            }
            if (i < items.size()) {
                bytes += items[i].size() + 1;
            }
        }
        const std::size_t pages = ranges.size();
        for (std::size_t page = 0; page < pages; ++page) {
            std::string script = std::format("window.dovahhubSetMuseum && window.dovahhubSetMuseum({{\"available\":true,\"send\":{},\"page\":{},\"pages\":{},\"items\":[",
                                             g_museumSend, page, pages);
            for (auto i = ranges[page].first; i < ranges[page].second; ++i) {
                script += i > ranges[page].first ? "," : "";
                script += items[i];
            }
            script += "]});";
            g_museumPages.push_back(std::move(script));
        }
        g_viewApi->ExecuteJavaScript(view, g_museumPages.front().c_str());
        logger::info("DovahHub: museum page 1 of {} sent ({} bytes, send {})", pages, g_museumPages.front().size(), g_museumSend);
        logger::info("DovahHub: museum sent in {} page(s): {} displayed, {} carried, {} found elsewhere, {} needed ({} replicas and {} unnamed left out) in {} ms",
                     pages, counts[0], counts[1], counts[2], counts[3], replicas, unnamed,
                     std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
    }

    void OnWebGetMuseum(const char*)
    {
        DovahHub::GameThread::Defer([]() { SendMuseum(); });
    }

    // Page: {send, page}: the next page of that send, or one that didn't arrive.
    void OnWebMuseumPage(const char* a_payload)
    {
        logger::info("DovahHub: museum page request received: {}", a_payload ? a_payload : "");
        // DHUB-191: clamped, as a negative or huge number cast to an unsigned type is undefined.
        const auto send = DovahHub::SafeNumber::ToInt<std::uint32_t>(ExtractJsonNumberField(a_payload, "send").value_or(0.0));
        const auto page = DovahHub::SafeNumber::ToInt<std::size_t>(ExtractJsonNumberField(a_payload, "page").value_or(0.0));
        DovahHub::GameThread::Defer([send, page]() {
            if (send != g_museumSend || page >= g_museumPages.size() || !g_viewApi || !g_viewApi->IsValid(g_museumView)) {
                logger::info("DovahHub: museum page {} of send {} not sent (current send {}, {} page(s))", page + 1, send, g_museumSend, g_museumPages.size());
                return;
            }
            g_viewApi->ExecuteJavaScript(g_museumView, g_museumPages[page].c_str());
            logger::info("DovahHub: museum page {} of {} sent ({} bytes, send {})", page + 1, g_museumPages.size(), g_museumPages[page].size(), send);
        });
    }
}
