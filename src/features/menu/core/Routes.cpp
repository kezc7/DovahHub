// DMN-57: direct routes from JSON files, so a route can be added or patched without a new DovahMenu.dll. The format
// mirrors core/Catalog.h's Route, RouteEntry, PapyrusCall and PropertyRead; README "Direct routes in JSON" has it.
#include "features/menu/core/Catalog.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <fstream>
#include <sstream>

namespace DovahMenu::Core
{
    namespace
    {
        bool SameId(std::string_view a_lhs, std::string_view a_rhs) { return ToLower(a_lhs) == ToLower(a_rhs); }

        bool Identifier(std::string_view a_text)
        {
            return !a_text.empty() && a_text.size() <= 128 &&
                   std::all_of(a_text.begin(), a_text.end(), [](unsigned char c) { return std::isalnum(c) || c == '_'; });
        }

        bool PluginName(std::string_view a_text)
        {
            if (a_text.size() < 5 || a_text.size() > 260 || a_text.find_first_of("/\\:") != std::string_view::npos) {
                return false;
            }
            const auto ext = ToLower(a_text.substr(a_text.size() - 4));
            return ext == ".esp" || ext == ".esm" || ext == ".esl";
        }

        // A local form ID: a number, or hex text ("00C325" or "0x00C325"). 0 is "no form"; above 0xFFFFFF is refused.
        bool FormId(const Json& a_value, std::uint32_t& a_out)
        {
            if (a_value.isNull()) {
                a_out = 0;
                return true;
            }
            if (a_value.isNumber()) {
                const double v = a_value.asNumber();
                if (v < 0 || v > 0xFFFFFF || v != static_cast<double>(static_cast<std::uint32_t>(v))) {
                    return false;
                }
                a_out = static_cast<std::uint32_t>(v);
                return true;
            }
            if (!a_value.isString()) {
                return false;
            }
            std::string_view text = a_value.asString();
            if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
                text.remove_prefix(2);
            }
            if (text.empty() || text.size() > 6 || !std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isxdigit(c); })) {
                return false;
            }
            a_out = static_cast<std::uint32_t>(std::stoul(std::string(text), nullptr, 16));
            return true;
        }

        // One call; a_why says what's wrong when it returns false.
        bool Call(const Json& a_call, PapyrusCall& a_out, std::string& a_why)
        {
            if (!a_call.isObject()) {
                a_why = "a call that isn't an object";
                return false;
            }
            a_out.script = a_call.text("script");
            a_out.function = a_call.text("function");
            if (!Identifier(a_out.script) || !Identifier(a_out.function)) {
                a_why = std::format("a call needs \"script\" and \"function\" (letters, digits, _), not \"{}\".\"{}\"", a_out.script, a_out.function);
                return false;
            }
            if (!FormId(a_call["form"], a_out.formId)) {
                a_why = std::format("{}.{}: \"form\" must be a local form ID up to FFFFFF", a_out.script, a_out.function);
                return false;
            }
            if (a_call.has("bool")) {
                if (!a_call["bool"].isBool()) {
                    a_why = std::format("{}.{}: \"bool\" must be true or false", a_out.script, a_out.function);
                    return false;
                }
                a_out.boolArgument = true;
                a_out.boolValue = a_call["bool"].asBool();
            }
            a_out.decides = a_call["decides"].asBool(false);
            return true;
        }

        bool Calls(const Json& a_entry, std::string_view a_field, std::vector<PapyrusCall>& a_out, std::string& a_why)
        {
            const Json& list = a_entry[a_field];
            if (list.isNull()) {
                return true;
            }
            if (!list.isArray()) {
                a_why = std::format("\"{}\" must be a list of calls", a_field);
                return false;
            }
            for (const auto& item : list.asArray()) {
                PapyrusCall call;
                std::string why;
                if (!Call(item, call, why)) {
                    a_why = std::format("\"{}\": {}", a_field, why);
                    return false;
                }
                a_out.push_back(std::move(call));
            }
            return true;
        }

        bool ReadEntry(const Json& a_entry, RouteEntry& a_out, std::string& a_why)
        {
            if (!a_entry.isObject()) {
                a_why = "an entry that isn't an object";
                return false;
            }
            a_out.id = a_entry.text("id");
            if (!IsSlug(a_out.id, 64)) {
                a_why = std::format("an entry's \"id\" must be letters, digits, _ . or - (got \"{}\")", a_out.id);
                return false;
            }
            a_out.name = a_entry.text("name", a_out.id);
            a_out.why = a_entry.text("why", "a routes file");
            a_out.knownIssue = a_entry.text("knownIssue");
            std::string why;
            if (!Calls(a_entry, "open", a_out.open, why) || !Calls(a_entry, "showing", a_out.showing, why) ||
                !Calls(a_entry, "close", a_out.close, why)) {
                a_why = std::format("{}: {}", a_out.id, why);
                return false;
            }
            if (a_out.showing.size() > 1) {
                a_why = std::format("{}: \"showing\" takes one call at most", a_out.id);
                return false;
            }
            if (const Json& key = a_entry["key"]; !key.isNull()) {
                a_out.key.script = key.text("script");
                a_out.key.property = key.text("property");
                if (!key.isObject() || !Identifier(a_out.key.script) || !Identifier(a_out.key.property) || !FormId(key["form"], a_out.key.formId) ||
                    a_out.key.formId == 0) {
                    a_why = std::format("{}: \"key\" needs \"form\" (not 0), \"script\" and \"property\"", a_out.id);
                    return false;
                }
            }
            if (const Json& view = a_entry["view"]; !view.isNull()) {
                a_out.viewMod = view.text("mod");
                a_out.viewName = view.text("name");
                if (!view.isObject() || a_out.viewMod.empty() || a_out.viewName.empty()) {
                    a_why = std::format("{}: \"view\" needs \"mod\" and \"name\" (Magelight's mod and view)", a_out.id);
                    return false;
                }
            }
            // The same rule the launcher has (Launcher.cpp LoadRoute): something must open it.
            if (a_out.open.empty() && a_out.viewName.empty() && a_out.key.property.empty()) {
                a_why = std::format("{}: nothing opens it (no \"open\" calls, \"key\" or \"view\")", a_out.id);
                return false;
            }
            return true;
        }

        std::string ReadAll(const std::filesystem::path& a_path)
        {
            std::ifstream in(a_path, std::ios::binary);
            std::ostringstream text;
            text << in.rdbuf();
            return text.str();
        }
    }

    std::vector<Route> ParseRoutes(std::string_view a_json, std::string_view a_where, std::vector<std::string>* a_problems)
    {
        const auto problem = [&](const std::string& a_text) {
            if (a_problems) {
                a_problems->push_back(std::format("routes {}: {}", a_where, a_text));
            }
        };
        if (a_json.size() >= 3 && a_json.substr(0, 3) == "\xEF\xBB\xBF") {
            a_json.remove_prefix(3);
        }
        std::string error;
        const auto root = Json::Parse(a_json, &error);
        if (!root || !root->isObject() || !(*root)["routes"].isArray()) {
            problem(root ? "it needs {\"routes\": [...]}" : "not JSON (" + error + ")");
            return {};
        }
        std::vector<Route> out;
        for (const auto& item : (*root)["routes"].asArray()) {
            Route route;
            route.id = item.text("id");
            route.plugin = item.text("plugin");
            const auto label = route.id.empty() ? std::string("a route with no id") : "route " + route.id;
            if (!item.isObject() || !IsSlug(route.id, 64)) {
                problem(std::format("{}: \"id\" must be the mod's folder name (letters, digits, _ . or -)", label));
                continue;
            }
            if (!PluginName(route.plugin)) {
                problem(std::format("{}: \"plugin\" must be a plugin file name ending .esp, .esm or .esl (got \"{}\")", label, route.plugin));
                continue;
            }
            const Json& entries = item["entries"];
            if (!entries.isArray() || entries.asArray().empty()) {
                problem(std::format("{}: \"entries\" must list at least one screen", label));
                continue;
            }
            bool ok = true;
            for (const auto& value : entries.asArray()) {
                RouteEntry entry;
                std::string why;
                if (!ReadEntry(value, entry, why)) {
                    problem(std::format("{}: {}", label, why));
                    ok = false;
                    break;
                }
                if (std::ranges::any_of(route.entries, [&](const RouteEntry& e) { return SameId(e.id, entry.id); })) {
                    problem(std::format("{}: two entries are called {}", label, entry.id));
                    ok = false;
                    break;
                }
                route.entries.push_back(std::move(entry));
            }
            if (!ok) {
                continue;
            }
            // The first screen is listed under the folder's own id (Merge, DMN-34).
            if (!SameId(route.entries.front().id, route.id)) {
                problem(std::format("{}: its first entry's id must be the route's id, {}", label, route.id));
                continue;
            }
            if (std::ranges::any_of(out, [&](const Route& r) { return SameId(r.id, route.id); })) {
                problem(std::format("{}: listed twice in this file; the first is kept", label));
                continue;
            }
            out.push_back(std::move(route));
        }
        return out;
    }

    std::vector<Route> OverrideRoutes(std::vector<Route> a_base, std::vector<Route> a_extra, std::string_view a_where, std::vector<std::string>* a_log)
    {
        for (auto& route : a_extra) {
            const auto it = std::ranges::find_if(a_base, [&](const Route& r) { return SameId(r.id, route.id); });
            if (a_log) {
                a_log->push_back(std::format("route {} ({}, {} screen{}) from {}{}", route.id, route.plugin, route.entries.size(),
                                             route.entries.size() == 1 ? "" : "s", a_where, it != a_base.end() ? ", in place of the one before" : ""));
            }
            if (it != a_base.end()) {
                *it = std::move(route);
            } else {
                a_base.push_back(std::move(route));
            }
        }
        // A screen id that two routes use would open the first one's screen only (FindRouteEntry): the later route's
        // screens with an id taken already are dropped, with a note.
        std::vector<std::string> seen;
        for (auto& route : a_base) {
            std::erase_if(route.entries, [&](const RouteEntry& e) {
                const auto key = ToLower(e.id);
                if (std::ranges::find(seen, key) != seen.end() && !SameId(e.id, route.id)) {
                    if (a_log) {
                        a_log->push_back(std::format("route {}: screen {} left out, another route has that id", route.id, e.id));
                    }
                    return true;
                }
                seen.push_back(key);
                return false;
            });
        }
        return a_base;
    }

    void LoadRoutes(const std::filesystem::path& a_folder, std::vector<std::string>* a_problems, std::vector<std::string>* a_log)
    {
        std::vector<std::filesystem::path> files;
        std::error_code error;
        if (std::filesystem::is_directory(a_folder, error)) {
            for (const auto& item : std::filesystem::directory_iterator(a_folder, error)) {
                if (item.is_regular_file(error) && ToLower(item.path().extension().string()) == ".json") {
                    files.push_back(item.path());
                }
            }
        }
        std::ranges::sort(files, [](const auto& a, const auto& b) { return ToLower(a.filename().string()) < ToLower(b.filename().string()); });
        auto routes = BuiltInRoutes();
        for (const auto& file : files) {
            const auto name = file.filename().string();
            routes = OverrideRoutes(std::move(routes), ParseRoutes(ReadAll(file), name, a_problems), name, a_log);
        }
        UseRoutes(std::move(routes));
    }
}
