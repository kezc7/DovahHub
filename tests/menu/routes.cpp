// DMN-57: direct routes from JSON files. The built-in routes stay as they are with no file; a file's route takes the
// place of the built-in one with its id, later files win, and a route that breaks a rule is left out with a reason.
#include "features/menu/core/Catalog.h"

#include <cstdio>
#include <fstream>

namespace
{
    // Devotion's built-in route, written as a routes file.
    constexpr const char* kDevotion = R"j({"routes": [{
        "id": "Devotion", "plugin": "Devotion.esp",
        "entries": [
            {"id": "Devotion", "name": "Devotion", "why": "the calls Devotion's own panel key makes",
             "open": [{"form": "00C325", "script": "PDV__ManagerQuest", "function": "PushDevotionPanel", "bool": true},
                      {"script": "PDV_PrismaBridge", "function": "OpenDevotionPanel", "decides": true}]},
            {"id": "Devotion.BookOfDays", "name": "Devotion: Book of Days",
             "open": [{"form": "0x03AFBE", "script": "PDV_MCM", "function": "OpenBookOfDaysFromMcm"}],
             "showing": [{"script": "PDV_PrismaBridge", "function": "IsJournalVisible"}],
             "close": [{"form": 49957, "script": "PDV__ManagerQuest", "function": "ClosePrismaJournal"}]}
        ]}]})j";
}

int RunRouteTests()
{
    using namespace DovahMenu::Core;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        if (!ok) {
            ++failures;
            std::printf("FAIL routes: %s\n", label);
        }
    };
    const auto same = [](const PapyrusCall& a, const PapyrusCall& b) {
        return a.formId == b.formId && a.script == b.script && a.function == b.function && a.boolArgument == b.boolArgument &&
               a.boolValue == b.boolValue && a.decides == b.decides;
    };
    const auto sameCalls = [&](const std::vector<PapyrusCall>& a, const std::vector<PapyrusCall>& b) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (!same(a[i], b[i])) return false;
        }
        return true;
    };

    check(KnownRoutes().size() == BuiltInRoutes().size() && KnownRoutes().size() == 2, "with no file, the routes in effect are the two built-in ones");

    // The same route as the built-in one, from JSON: every field the launcher reads.
    std::vector<std::string> problems;
    const auto parsed = ParseRoutes(kDevotion, "devotion.json", &problems);
    check(problems.empty() && parsed.size() == 1, "Devotion's route reads without a problem");
    const auto* builtIn = FindRoute("Devotion");
    if (parsed.size() == 1 && builtIn && parsed[0].entries.size() == builtIn->entries.size()) {
        const auto& a = parsed[0];
        check(a.plugin == builtIn->plugin, "the plugin");
        for (std::size_t i = 0; i < a.entries.size(); ++i) {
            const auto& x = a.entries[i];
            const auto& y = builtIn->entries[i];
            check(x.id == y.id && x.name == y.name, "each screen's id and name");
            check(sameCalls(x.open, y.open) && sameCalls(x.showing, y.showing) && sameCalls(x.close, y.close),
                  "its open, showing and close calls (form IDs as hex text, 0x text or a number)");
        }
        check(a.entries[0].why == builtIn->entries[0].why, "the why for the notes");
    } else {
        check(false, "Devotion's route has both screens");
    }

    // The Crown's Ledger's shape: a key read from a property, on a Magelight view, with a known issue.
    problems.clear();
    const auto ledger = ParseRoutes(R"j({"routes":[{"id":"BHKSCrownsLedger","plugin":"BecomeKingofSkyrimTNG.esp","entries":[
        {"id":"BHKSCrownsLedger","name":"Crown's Ledger","key":{"form":"000D64","script":"BHKSCrownsLedgerQuest","property":"OpenKey"},
         "view":{"mod":"BHKSCrownsLedger","name":"ledger-v3"},"knownIssue":"a note"}]}]})j", "ledger.json", &problems);
    check(problems.empty() && ledger.size() == 1 && ledger[0].entries[0].key.formId == 0xD64 && ledger[0].entries[0].key.property == "OpenKey" &&
              ledger[0].entries[0].viewName == "ledger-v3" && ledger[0].entries[0].knownIssue == "a note",
          "a key property, a Magelight view and a known issue");

    // Each broken rule leaves the route out with one line, and the good routes in the same file stay.
    const char* broken[] = {
        R"j({"routes":[{"id":"A","plugin":"A.txt","entries":[{"id":"A","open":[{"script":"S","function":"F"}]}]}]})j",               // plugin name
        R"j({"routes":[{"id":"A","plugin":"A.esp","entries":[{"id":"B","open":[{"script":"S","function":"F"}]}]}]})j",               // first id
        R"j({"routes":[{"id":"A","plugin":"A.esp","entries":[{"id":"A","open":[{"script":"S S","function":"F"}]}]}]})j",             // script name
        R"j({"routes":[{"id":"A","plugin":"A.esp","entries":[{"id":"A","open":[{"form":"1000000","script":"S","function":"F"}]}]}]})j", // form
        R"j({"routes":[{"id":"A","plugin":"A.esp","entries":[{"id":"A"}]}]})j",                                                       // nothing opens it
        R"j({"routes":[{"id":"A","plugin":"A.esp","entries":[{"id":"A","open":[{"script":"S","function":"F"}],"showing":[{"script":"S","function":"F"},{"script":"S","function":"G"}]}]}]})j",
        R"j({"routes":[{"id":"A","plugin":"A.esp","entries":[{"id":"A","key":{"script":"S","property":"P"}}]}]})j",                 // key without a form
        R"j({"routes":[{"id":"A","plugin":"A.esp","entries":[{"id":"A","open":[{"script":"S","function":"F","bool":"yes"}]}]}]})j",  // bool
        R"j({"routes":[{"id":"A","plugin":"A.esp","entries":[]}]})j",                                                                 // no screens
        R"j({"routes":[{"id":"a/b","plugin":"A.esp","entries":[{"id":"a/b","open":[{"script":"S","function":"F"}]}]}]})j",           // id
        R"j({"routes": {}})j",
        R"j(not json)j",
    };
    int refused = 0;
    for (const auto* text : broken) {
        problems.clear();
        if (ParseRoutes(text, "bad.json", &problems).empty() && problems.size() == 1 && problems[0].starts_with("routes bad.json: ")) {
            ++refused;
        }
    }
    check(refused == static_cast<int>(std::size(broken)), "every broken route is left out with one line naming the file");
    problems.clear();
    const auto mixed = ParseRoutes(R"j({"routes":[{"id":"A","plugin":"A.esp","entries":[{"id":"A"}]},
        {"id":"B","plugin":"B.esm","entries":[{"id":"B","open":[{"script":"S","function":"F"}]}]}]})j", "mixed.json", &problems);
    check(mixed.size() == 1 && mixed[0].id == "B" && problems.size() == 1, "a bad route doesn't take the good one beside it with it");

    // Overrides: a file's route replaces the built-in one of its id, adds new ones, and a later file wins.
    std::vector<std::string> notes;
    auto routes = OverrideRoutes(BuiltInRoutes(), ParseRoutes(R"j({"routes":[
        {"id":"devotion","plugin":"Devotion.esp","entries":[{"id":"devotion","name":"Devotion (patched)","open":[{"script":"PDV_PrismaBridge","function":"OpenDevotionPanel"}]}]},
        {"id":"NewMod","plugin":"NewMod.esp","entries":[{"id":"NewMod","name":"New Mod","open":[{"script":"NM_Menu","function":"Open"}]},
                                                       {"id":"NewMod.Extra","open":[{"script":"NM","function":"Extra"}]}]}]})j", "a.json", nullptr),
        "a.json", &notes);
    check(routes.size() == 3, "one route replaced, one added");
    UseRoutes(routes);
    check(FindRoute("Devotion") && FindRoute("Devotion")->entries.size() == 1 && FindRoute("Devotion")->entries[0].name == "Devotion (patched)",
          "the file's Devotion is the one in effect");
    check(!FindRouteEntry("Devotion.BookOfDays"), "the patched Devotion has no Book of Days screen");
    check(FindRouteEntry("NewMod") && FindRouteEntry("NewMod")->open.size() == 1, "a new route's screen is found by its id");
    check(notes.size() == 2 && notes[0].find("in place of the one before") != std::string::npos && notes[1].find("from a.json") != std::string::npos,
          "the notes says which route came from where and what it replaced");

    // A new route lists its mod's folder like the built-in ones (Merge, DMN-33).
    MergeOptions options;
    options.hubKey = Keys::kHome;
    options.routes = { "newmod" };
    Entry folder;
    folder.id = "NewMod";
    folder.name = "NewMod";
    const auto listed = Merge({}, {}, { folder }, options);
    check(listed.size() == 2 && listed[0].method == OpenMethod::PapyrusRoute && listed[0].route == "NewMod" && listed[0].name == "New Mod" &&
              listed[1].id == "NewMod.Extra",
          "a mod with a route from a file is listed and opened through it, one entry per screen");

    // A screen id another route already uses is left out of the later route, with a note.
    notes.clear();
    const auto clash = OverrideRoutes(BuiltInRoutes(), ParseRoutes(R"j({"routes":[{"id":"Thief","plugin":"Thief.esp","entries":[
        {"id":"Thief","open":[{"script":"T","function":"Open"}]},{"id":"Devotion.BookOfDays","open":[{"script":"T","function":"Steal"}]}]}]})j",
                                                                   "c.json", nullptr), "c.json", &notes);
    check(clash.size() == 3 && clash[2].entries.size() == 1 && clash[0].entries.size() == 2 &&
              std::ranges::any_of(notes, [](const std::string& n) { return n.find("Devotion.BookOfDays left out") != std::string::npos; }),
          "a screen id is in effect once: the built-in Book of Days stays, the later copy is left out");

    // LoadRoutes: the files in name order over the built-ins; no folder means the built-ins.
    const auto folderPath = std::filesystem::temp_directory_path() / "dovahmenu-routes-test";
    std::error_code error;
    std::filesystem::remove_all(folderPath, error);
    std::filesystem::create_directories(folderPath, error);
    std::ofstream file_b(folderPath / "b.json");
    file_b << R"j({"routes":[{"id":"Z","plugin":"Z.esp","entries":[{"id":"Z","name":"from b","open":[{"script":"S","function":"F"}]}]}]})j";
    std::ofstream file_a(folderPath / "A.json");
    file_a << R"j({"routes":[{"id":"Z","plugin":"Z.esp","entries":[{"id":"Z","name":"from a","open":[{"script":"S","function":"F"}]}]}]})j";
    std::ofstream file_txt(folderPath / "notes.txt");
    file_txt << "not a route";
    file_b.close();
    file_a.close();
    file_txt.close();
    problems.clear();
    notes.clear();
    LoadRoutes(folderPath, &problems, &notes);
    check(problems.empty() && KnownRoutes().size() == 3 && FindRoute("Z") && FindRoute("Z")->entries[0].name == "from b",
          "every .json in name order (A.json then b.json), the later one winning; other files ignored");
    LoadRoutes(folderPath / "missing", &problems, &notes);
    check(KnownRoutes().size() == 2 && FindRoute("Devotion") && FindRoute("Devotion")->entries.size() == 2, "no folder: the built-in routes");
    std::filesystem::remove_all(folderPath, error);

    UseRoutes(BuiltInRoutes());
    return failures;
}
