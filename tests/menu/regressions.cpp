#include "features/menu/core/Catalog.h"
#include "features/menu/core/File.h"
#include "features/menu/core/Ini.h"
#include "features/menu/core/Locale.h"
#include "features/menu/core/Relay.h"
#include "features/menu/core/Transaction.h"
#include <cstdio>
#include <fstream>
#include <set>

int RunRegressionTests()
{
    using namespace DovahMenu::Core;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) { if (!ok) { ++failures; std::printf("FAIL regression: %s\n", label); } };
    std::string error;
    check(Json::Parse(std::string(64,'[')+"0"+std::string(64,']')).has_value(), "ordinary bounded nesting remains valid");
    check(!Json::Parse(std::string(30000,'[')+"0"+std::string(30000,']'), &error), "deep metadata rejected without stack overflow");
    check(error.find("limit") != std::string::npos, "depth failure has a useful diagnostic");

    MergeOptions options; options.hubKey = Keys::kHome;
    Entry mod; mod.id = "Test"; mod.name = "Test"; mod.relay = *Keys::ParseChord("N"); mod.method = OpenMethod::RelayKey;
    check(Merge({}, {}, {mod}, options).size() == 1, "a folder with a key is listed");
    options.relayKeys["test"] = *Keys::ParseChord("Home");
    check(Merge({}, {}, {mod}, options).empty(), "a relay on the hub's own key is refused, so the mod is not listed");
    check(!RelayAllowed(*Keys::ParseChord("Shift+Home"),Keys::kHome), "modified hub-key relay rejected too");
    check(!RelayAllowed(*Keys::ParseChord("PageUp"),Keys::kHome), "host-reserved relay rejected");
    check(RelayAllowed(*Keys::ParseChord("Shift+N"),Keys::kHome), "normal relay remains supported");
    check(Keys::FromName(Keys::ToName(0x56)) == 0x56u, "international scancodes survive display and persistence");

    // DMN-54: small edge cases.
    {
        MergeOptions plain; plain.hubKey = Keys::kHome;
        Entry bare; bare.id = "Both"; bare.name = "Both";  // a Magelight folder with nothing to open it by
        Entry keyed = bare; keyed.relay = *Keys::ParseChord("F7"); keyed.method = OpenMethod::RelayKey;
        const auto both = Merge({}, { bare }, { keyed }, plain);
        check(both.size() == 1 && both[0].method == OpenMethod::RelayKey, "an unopenable folder doesn't hide an openable one of the same id");
        Entry manifest; manifest.id = "Panel"; manifest.name = "Panel"; manifest.method = OpenMethod::MagelightUIMode; manifest.viewName = "main";
        MergeOptions refusedLine = plain; refusedLine.relayKeys["panel"] = *Keys::ParseChord("Home");
        const auto kept = Merge({}, { manifest }, {}, refusedLine);
        check(kept.size() == 1 && kept[0].method == OpenMethod::MagelightUIMode, "a refused [RelayKeys] line leaves a manifest mod's own way to open it");
        check(Merge({}, {}, { mod }, options).empty(), "a refused line over a keyed folder still drops it (unchanged)");

        const auto lone = Json::Parse(R"("a\uD800Ab")");
        check(lone && lone->asString() == "a\xEF\xBF\xBD" "Ab", "a high surrogate without its low half is U+FFFD and the next escape is kept");
        const auto pair = Json::Parse(R"("😀")");
        check(pair && pair->asString() == "\xF0\x9F\x98\x80", "a surrogate pair is still one character");
        const auto low = Json::Parse(R"("\uDC00")");
        check(low && low->asString() == "\xEF\xBF\xBD", "a lone low surrogate is U+FFFD");

        check(Keys::FromName("057") == 57u && Keys::FromName("Key 057") == 57u, "a zero-padded scancode is decimal, not octal");
        check(Keys::FromName("0x39") == 0x39u && Keys::FromName("199") == 199u, "hex and decimal scancodes still read");
    }
    const auto duplicate = Ini::SetValue("[RelayKeys]\nTest=N\ntest=F3\n", "RelayKeys", "test", "off");
    check(Ini::Parse(duplicate).section("RelayKeys")->entries.size()==1, "relay persistence removes duplicate overrides");
    check(Ini::Parse("[General]\nLanguage=fr ; French\nPauseGame=true # pause\n").getString("General","Language","")=="fr", "documented inline INI comments do not corrupt language values");
    check(Ini::Parse("[RelayKeys]\nTest=Shift+;\n").getString("RelayKeys","Test","")=="Shift+;", "literal semicolon key remains supported");
    // DMN-50: a saved value lands in the section Parse reads, whatever the header looks like.
    for (const char* file : { "\xEF\xBB\xBF[General]\r\nHotkey=Home\r\n", "[ General ]\r\nHotkey=Home\r\n", "[General] ; DovahMenu\r\nHotkey=Home\r\n",
                              "\xEF\xBB\xBF[ general ] # x\r\nHotkey=Home\r\n[Debug]\r\nSelfTest=true\r\n" }) {
        const auto saved = Ini::SetValue(file, "General", "Hotkey", "F11");
        check(Ini::Parse(saved).getString("General", "Hotkey", "") == "F11", "a value saved under an unusual header is read back");
        const std::string before(file);
        check(std::count(saved.begin(), saved.end(), '[') == std::count(before.begin(), before.end(), '['), "no second [General] is appended");
        check(saved.size() + 1 == before.size(), "only the one value changed (Home -> F11)");
    }
    const auto selfTest = Ini::SetValue("\xEF\xBB\xBF[ Debug ]\nSelfTest=true\n", "Debug", "SelfTest", "false");
    check(!Ini::Parse(selfTest).getBool("Debug", "SelfTest", true), "SelfTest=false sticks after a BOM and a spaced header");
    check(selfTest.rfind("\xEF\xBB\xBF", 0) == 0, "the BOM is kept");

    struct Fake {
        bool focused = true;
        std::set<std::uint32_t> held;
        std::vector<std::pair<std::uint32_t,bool>> events;
        int rejectDown = 0;
        bool Send(std::uint32_t key, bool down) {
            if (down && rejectDown && --rejectDown == 0) return false;
            events.emplace_back(key,down);
            if (down) held.insert(key); else held.erase(key);
            return true;
        }
    } fake;
    const auto make = [&]() { return Relay::Sequence({[&] {return fake.focused;},[&](auto key) {return fake.held.count(key)!=0;},[&](auto key,auto down) {return fake.Send(key,down);}}); };
    auto sequence = make();
    const auto chord = *Keys::ParseChord("Shift+N");
    check(sequence.Start(chord), "relay starts"); sequence.Tick(); fake.focused = false; sequence.Tick();
    check(!sequence.Busy() && !sequence.Succeeded(), "focus loss cancels the relay");
    check(fake.events.size() == 2 && !fake.events.back().second && fake.held.empty(), "focus loss releases only injected modifiers and never types the main key");
    fake = {}; fake.held.insert(0x2A); sequence = make();
    check(sequence.Start(chord), "relay may borrow an already-held modifier");
    for (int i=0;i<4;++i) sequence.Tick();
    check(sequence.Succeeded() && fake.held.count(0x2A), "physical modifier remains held after the relay");
    check(fake.events.size()==2, "borrowed modifier is never injected or released");
    check(!sequence.Start(*Keys::ParseChord("N")), "unrequested held modifiers cannot change the target chord");
    fake = {}; fake.rejectDown = 2; sequence = make(); sequence.Start(chord); sequence.Tick(); sequence.Tick();
    check(!sequence.Busy() && !sequence.Succeeded() && fake.held.empty(), "failed main key-down balances a partial chord");
    fake = {}; sequence = make(); sequence.Start(chord);
    check(!sequence.Start(chord), "overlapping relay is rejected");
    sequence.Cancel();

    // DMN-28: a relay waits until the game has its input back (menus clear for 3 intervals in a row).
    Relay::Settle settle(3, 10);
    settle.Begin();
    check(settle.Tick(false) == Relay::Settle::Step::Waiting && settle.Tick(false) == Relay::Settle::Step::Waiting, "the key waits while a menu is in front of the game");
    check(settle.Tick(true) == Relay::Settle::Step::Waiting && settle.Tick(true) == Relay::Settle::Step::Waiting, "one or two clear intervals are not enough");
    check(settle.Tick(false) == Relay::Settle::Step::Waiting, "a menu coming back starts the count again");
    check(settle.Tick(true) == Relay::Settle::Step::Waiting && settle.Tick(true) == Relay::Settle::Step::Waiting && settle.Tick(true) == Relay::Settle::Step::Ready, "three clear intervals in a row let the key go");
    check(settle.Waited() == 8, "the wait is counted in input intervals");
    settle.Begin();
    Relay::Settle::Step last = Relay::Settle::Step::Waiting;
    for (int i = 0; i < 10; ++i) { last = settle.Tick(false); }
    check(last == Relay::Settle::Step::TimedOut, "a menu that never closes does not hold the key forever");
    settle.Begin();
    check(settle.Tick(true) == Relay::Settle::Step::Waiting, "Begin starts a fresh wait");

    // DMN-31: the load-time list of mods DovahMenu still opens by pressing a key.
    {
        MergeOptions relayOptions; relayOptions.hubKey = Keys::kHome;
        const auto folder = [](const char* id, const char* key) {
            Entry e; e.id = id; e.name = id; e.source = Source::Folder; e.method = OpenMethod::RelayKey; e.relay = *Keys::ParseChord(key); e.hotkey = key;
            return e;
        };
        auto merged = Merge({}, {}, { folder("MiniPets", "Shift+B") }, relayOptions);
        check(RelayedSummary(merged, relayOptions) == "MiniPets (Shift+B, from its dovahmenu.json)", "a dovahmenu.json key is listed as a key press, with where it came from");
        relayOptions.relayKeys["sanguinestrade"] = *Keys::ParseChord("F7");
        Entry plain; plain.id = "SanguinesTrade"; plain.name = "SanguinesTrade"; plain.source = Source::Folder;
        merged = Merge({}, {}, { folder("MiniPets", "Shift+B"), plain }, relayOptions);
        check(RelayedSummary(merged, relayOptions) == "MiniPets (Shift+B, from its dovahmenu.json), SanguinesTrade (F7, from [RelayKeys])",
              "a [RelayKeys] line is listed too, saying so");
        Entry registered; registered.id = "MiniPets"; registered.name = "MiniPets"; registered.callbackEntry = 1;
        merged = Merge({ registered }, {}, { folder("MiniPets", "Shift+B") }, relayOptions);
        check(merged.size() == 1 && merged[0].method == OpenMethod::Callback && merged[0].hotkey == "Shift+B",
              "once MiniPets registers, its callback replaces the key press and its key is still known");
        check(RelayedSummary(merged, relayOptions).empty(), "a registered mod is not on the key-press list (the DMN-31 goal)");
        check(RelayedSummary({}, relayOptions).empty(), "no mods, no list");
    }

    // DMN-36: Become High King of Skyrim's Crown's Ledger has no open function: DovahMenu reads the key the player bound
    // from its ledger quest and presses it, then asks Magelight whether the ledger's view is up.
    {
        const auto* king = FindRoute("bhkscrownsledger");
        check(king && king->id == "BHKSCrownsLedger" && king->plugin == "BecomeKingofSkyrimTNG.esp" && king->entries.size() == 1,
              "DMN-36: High King's ledger has a built-in route for its Magelight folder, needing BecomeKingofSkyrimTNG.esp");
        const auto* ledger = king ? &king->entries[0] : nullptr;
        check(ledger && ledger->id == "BHKSCrownsLedger" && ledger->name == "Crown's Ledger" && ledger->open.empty() && ledger->showing.empty() &&
                  ledger->close.empty(),
              "one screen, Crown's Ledger, with no open function to call");
        check(ledger && ledger->key.formId == 0x000D64 && ledger->key.script == "BHKSCrownsLedgerQuest" && ledger->key.property == "OpenKey",
              "its key is the OpenKey property of BHKSCrownsLedgerQuest on quest 000D64 (AABecomeKingSkyrim), which its MCM changes");
        check(ledger && ledger->viewMod == "BHKSCrownsLedger" && ledger->viewName == "ledger-v3", "and its screen is the Magelight view ledger-v3");
        check(ledger && ledger->knownIssue.find("RegisterListener \"bhksMarch\" never returns") != std::string::npos &&
                  ledger->knownIssue.find("1.9.0") != std::string::npos,
              "the known hang in its setup is kept, for the log when nothing opens");
        check(FindRouteEntry("bhkscrownsledger") == ledger, "found by its id");

        check(RouteKeyProblem(0x3D, Keys::kHome).empty() && RouteKeyProblem(0xD2, Keys::kHome).empty() && RouteKeyProblem(0x100, Keys::kHome).empty(),
              "a keyboard key or a mouse button can be pressed");
        check(RouteKeyProblem(0, Keys::kHome) == "no key is bound (it holds 0)" && RouteKeyProblem(-1, Keys::kHome).find("no key is bound") == 0,
              "an unbound key says so");
        check(RouteKeyProblem(0xC7, Keys::kHome).find("its key is Home, which is also DovahMenu's own key") == 0 && RouteKeyProblem(0xC7, 0x3D).empty(),
              "High King's default, Home, is refused while DovahMenu is on Home too, and pressed once DovahMenu has another key");
        check(RouteKeyProblem(0xC9, Keys::kHome).find("PageUp, Magelight's own key") != std::string::npos, "PageUp is Magelight's");
        check(!RouteKeyProblem(0x01, Keys::kHome).empty() && !RouteKeyProblem(0xDB, Keys::kHome).empty() && !RouteKeyProblem(266, Keys::kHome).empty() &&
                  !RouteKeyProblem(0x1000, Keys::kHome).empty(),
              "Esc, a Windows key, a controller button and nonsense are refused");

        const auto folder = [](const char* id) { Entry e; e.id = id; e.name = id; e.source = Source::Folder; e.where = "Magelight folder"; return e; };
        MergeOptions o; o.hubKey = Keys::kHome;
        std::vector<std::string> skipped;
        auto merged = Merge({}, { folder("BHKSCrownsLedger") }, {}, o, &skipped);
        check(merged.empty() && skipped.size() == 1 && skipped[0].find("BecomeKingofSkyrimTNG.esp isn't loaded") != std::string::npos,
              "without BecomeKingofSkyrimTNG.esp it isn't listed, and the log says why");
        auto absent = RouteAbsences(merged, { "BHKSCrownsLedger" }, o.routes);
        check(absent.size() == 3 && absent[2].first == "BHKSCrownsLedger" && absent[2].second == "BecomeKingofSkyrimTNG.esp isn't loaded",
              "the self-test is told the ledger is missing because BecomeKingofSkyrimTNG.esp isn't loaded");
        absent = RouteAbsences({}, {}, {});
        check(absent.size() == 3 && absent[2].second == "BHKSCrownsLedger isn't installed (no PrismaUI view or Magelight folder named BHKSCrownsLedger)",
              "or that High King isn't installed at all");
        o.routes = { "bhkscrownsledger" };
        merged = Merge({}, { folder("BHKSCrownsLedger") }, {}, o, &skipped);
        check(merged.size() == 1 && merged[0].name == "Crown's Ledger" && merged[0].method == OpenMethod::PapyrusRoute,
              "with it loaded, Crown's Ledger is listed");
        o.relayKeys["bhkscrownsledger"] = *Keys::ParseChord("F8");
        merged = Merge({}, { folder("BHKSCrownsLedger") }, {}, o);
        check(merged.size() == 1 && Keys::ChordName(merged[0].relay) == "F8",
              "a [RelayKeys] line is still its fallback when the route can't open it");
    }

    // DMN-33/34: Devotion (a PrismaUI view with no registration and no key) opens through its own Papyrus calls,
    // as two entries (its panel and its Book of Days), and every folder left out is named with its reason.
    {
        const auto* devotion = FindRoute("devotion");
        check(devotion && devotion->id == "Devotion" && devotion->plugin == "Devotion.esp" && devotion->entries.size() == 2,
              "Devotion has a built-in route with two screens, found case-insensitively");
        const auto* panel = devotion ? &devotion->entries[0] : nullptr;
        check(panel && panel->id == "Devotion" && panel->name == "Devotion" && panel->open.size() == 2 && panel->showing.empty() && panel->close.empty(),
              "the panel keeps DMN-33's id; it's a focused menu, so DMN-30's watch and Esc still apply");
        check(panel && panel->open[0].formId == 0x00C325 && panel->open[0].script == "PDV__ManagerQuest" &&
                  panel->open[0].function == "PushDevotionPanel" && panel->open[0].boolArgument && panel->open[0].boolValue && !panel->open[0].decides,
              "the panel first pushes its data on Devotion's manager quest, as its key does (PushDevotionPanel(True))");
        check(panel && panel->open[1].formId == 0 && panel->open[1].script == "PDV_PrismaBridge" &&
                  panel->open[1].function == "OpenDevotionPanel" && !panel->open[1].boolArgument && panel->open[1].decides,
              "then opens it through the bridge's global native, whose Bool says if it opened");
        const auto* journal = devotion ? &devotion->entries[1] : nullptr;
        check(journal && journal->id == "Devotion.BookOfDays" && journal->name == "Devotion: Book of Days" && journal->open.size() == 1 &&
                  journal->open[0].formId == 0x03AFBE && journal->open[0].script == "PDV_MCM" && journal->open[0].function == "OpenBookOfDaysFromMcm",
              "the Book of Days opens with Devotion's own OpenBookOfDaysFromMcm on its MCM quest (03AFBE)");
        check(journal && journal->showing.size() == 1 && journal->showing[0].script == "PDV_PrismaBridge" && journal->showing[0].function == "IsJournalVisible",
              "the journal is an overlay, not a menu: Devotion's IsJournalVisible says it's up");
        check(journal && journal->close.size() == 1 && journal->close[0].formId == 0x00C325 && journal->close[0].function == "ClosePrismaJournal",
              "and the self-test closes it the way its key does, with ClosePrismaJournal on the manager quest");
        const Route* owner = nullptr;
        check(FindRouteEntry("devotion.bookofdays", &owner) == journal && owner == devotion && FindRouteEntry("Devotion") == panel,
              "each screen is found by its own id, with its route");
        check(!FindRoute("OStim") && !FindRoute("") && !FindRouteEntry("BookOfDays"), "no route for a mod nobody wrote one for");

        const auto folder = [](const char* id) { Entry e; e.id = id; e.name = id; e.source = Source::Folder; e.where = "PrismaUI view"; return e; };
        MergeOptions o; o.hubKey = Keys::kHome;
        std::vector<std::string> skipped;
        auto merged = Merge({}, {}, { folder("Devotion") }, o, &skipped);
        check(merged.empty() && skipped.size() == 1 && skipped[0].find("Devotion.esp isn't loaded") != std::string::npos,
              "the route needs Devotion.esp loaded; without it neither screen is listed and the log says why");
        auto absent = RouteAbsences(merged, { "Devotion" }, o.routes);
        check(absent.size() == 3 && absent[0].first == "Devotion" && absent[1].first == "Devotion.BookOfDays" && absent[1].second == "Devotion.esp isn't loaded",
              "the self-test is told both screens are missing because Devotion.esp isn't loaded");
        absent = RouteAbsences({}, {}, {});
        check(absent.size() == 3 && absent[0].second.find("Devotion isn't installed") == 0,
              "without the folder, the reason is that Devotion isn't installed");

        o.routes = { "devotion" };
        skipped.clear();
        merged = Merge({}, {}, { folder("Devotion") }, o, &skipped);
        check(merged.size() == 2 && merged[0].id == "Devotion" && merged[1].id == "Devotion.BookOfDays" && merged[1].name == "Devotion: Book of Days",
              "with Devotion.esp loaded, both screens are listed, the journal named after the mod so the two sit together");
        check(merged.size() == 2 && merged[1].method == OpenMethod::PapyrusRoute && merged[1].route == "Devotion.BookOfDays" &&
                  merged[0].method == OpenMethod::PapyrusRoute && merged[0].route == "Devotion" && merged[0].relay.empty() && merged[1].relay.empty(),
              "each opens directly, with no key");
        const auto devotionAbsent = RouteAbsences(merged, { "Devotion" }, o.routes);
        check(skipped.empty() && RelayedSummary(merged, o).empty() && devotionAbsent.size() == 1 && devotionAbsent[0].first == "BHKSCrownsLedger",
              "a routed mod is neither skipped, nor on the key-press list, nor missing from the self-test (only the uninstalled ledger is)");
        check(merged.size() == 2 && CheckedByLauncher(merged[1]) && !CheckedByLauncher(merged[0]),
              "the journal is checked by the launcher (no menu to watch); the panel by DMN-30's menu watch");
        check(RouteSummary(merged) == "Devotion (Devotion.esp): Devotion = PDV__ManagerQuest.PushDevotionPanel then PDV_PrismaBridge.OpenDevotionPanel; "
                                      "Devotion: Book of Days = PDV_MCM.OpenBookOfDaysFromMcm",
              "the load log names each screen and the calls that open it");
        check(RouteSummary({}).empty(), "nothing routed, no line");
        check(std::string(MethodName(OpenMethod::PapyrusRoute)) == "papyrus-route", "the launch log names the route");

        o.relayKeys["devotion"] = *Keys::ParseChord("F3");
        o.relayKeys["devotion.bookofdays"] = *Keys::ParseChord("F4");
        merged = Merge({}, {}, { folder("Devotion") }, o);
        check(merged.size() == 2 && Keys::ChordName(merged[0].relay) == "F3" && Keys::ChordName(merged[1].relay) == "F4",
              "each screen takes a [RelayKeys] key under its own id as its fallback; the direct route is tried first");
        o.relayKeys["devotion.bookofdays"] = *Keys::ParseChord("Home");
        merged = Merge({}, {}, { folder("Devotion") }, o);
        check(merged.size() == 2 && merged[1].relay.empty(), "a fallback key DovahMenu won't press is dropped");
        o.relayKeys.clear();

        Entry reg; reg.id = "Devotion"; reg.name = "Devotion"; reg.callbackEntry = 7;
        merged = Merge({ reg }, {}, { folder("Devotion") }, o);
        check(merged.size() == 1 && merged[0].method == OpenMethod::Callback, "if Devotion ever registers, its own callback wins over the route");
        absent = RouteAbsences(merged, { "Devotion" }, o.routes);
        check(absent.size() == 3 && absent[1].second.find("listed another way") != std::string::npos, "and the self-test says why the route isn't used");

        Entry manifest; manifest.id = "Devotion"; manifest.name = "Devotion"; manifest.source = Source::MagelightManifest;
        manifest.method = OpenMethod::MagelightUIMode; manifest.where = "Magelight folder";
        merged = Merge({}, { manifest }, {}, o);
        check(merged.size() == 1 && merged[0].method == OpenMethod::MagelightUIMode, "a Magelight manifest keeps Magelight's own way to open it");

        // The 14 Nov profile: 9 of 25 registrations, 4 Magelight folders and 10 PrismaUI views, as the log counted them.
        MergeOptions live; live.hubKey = Keys::kHome; live.routes = { "devotion" };
        for (const auto& [id, key] : std::vector<std::pair<const char*, const char*>>{
                 { "dovahhub", "N" }, { "chronicle", "Shift+N" }, { "dragonbornxp", "Shift+B" }, { "tailor", "F7" }, { "sanguinestrade", "F6" } }) {
            live.relayKeys[id] = *Keys::ParseChord(key);
        }
        const auto reg2 = [](const char* id, std::uint32_t n, bool enabled = true) { Entry e; e.id = id; e.name = id; e.callbackEntry = n; e.enabled = enabled; return e; };
        std::vector<Entry> registeredMods{ reg2("Chronicle", 1), reg2("DovahHub", 2), reg2("DovahFollowerControl", 3), reg2("DovahFollowerControl.wheel", 4),
                                           reg2("DovahHub.damage", 5), reg2("DovahStable", 7), reg2("MiniPets", 8), reg2("DovahHub.settings", 25) };
        std::vector<Entry> views;
        for (const char* id : { "Devotion", "DovahFollowerControl", "DovahHub", "DovahStable", "DovahWheel", "Estates", "MiniPets", "OStim", "SanguinesTrade", "Tailor" }) {
            views.push_back(folder(id));
        }
        std::vector<Entry> magelightFolders;
        for (const char* id : { "BHKSCrownsLedger", "Chronicle", "DovahMenu", "OGaze" }) {
            Entry e = folder(id); e.where = "Magelight folder"; magelightFolders.push_back(e);
        }
        skipped.clear();
        merged = Merge(registeredMods, magelightFolders, views, live, &skipped);
        std::string order;
        for (const auto& e : merged) { order += e.id + ","; }
        check(order == "Chronicle,Devotion,Devotion.BookOfDays,DovahFollowerControl,DovahHub,DovahStable,MiniPets,SanguinesTrade,Tailor,",
              "the 15 Nov profile lists Devotion's panel and its Book of Days beside the seven it already listed");
        std::string named;
        for (const auto& line : skipped) { named += line.substr(0, line.find(':')) + ","; }
        check(named == "Magelight folder BHKSCrownsLedger,Magelight folder OGaze,PrismaUI view DovahWheel,PrismaUI view Estates,PrismaUI view OStim,",
              "every view and folder it leaves out is named; nothing is dropped silently");
        check(skipped.size() == 5 && skipped[4].find("add OStim=<its open key> under [RelayKeys]") != std::string::npos,
              "each says what would list it");
        check(skipped[0] == "Magelight folder BHKSCrownsLedger: DovahMenu can open it directly, but BecomeKingofSkyrimTNG.esp isn't loaded",
              "DMN-36: High King's ledger folder without its plugin says DovahMenu could open it, but the plugin isn't loaded");
        check(named.find("DovahMenu") == std::string::npos && named.find(".wheel") == std::string::npos && named.find(".settings") == std::string::npos,
              "DovahMenu itself and registered sub-entries aren't reported as skipped");

        // DMN-36: the same profile with Become High King of Skyrim loaded. Its Magelight folder has no manifest and no
        // key DovahMenu knows, so it's listed through the built-in route as "Crown's Ledger".
        live.routes = { "devotion", "bhkscrownsledger" };
        skipped.clear();
        merged = Merge(registeredMods, magelightFolders, views, live, &skipped);
        order.clear();
        for (const auto& e : merged) { order += e.id + ","; }
        check(order == "Chronicle,BHKSCrownsLedger,Devotion,Devotion.BookOfDays,DovahFollowerControl,DovahHub,DovahStable,MiniPets,SanguinesTrade,Tailor,",
              "DMN-36: with BecomeKingofSkyrimTNG.esp loaded, the ledger is listed, sorted by its name");
        const auto ledger = std::ranges::find_if(merged, [](const Entry& e) { return e.id == "BHKSCrownsLedger"; });
        check(ledger != merged.end() && ledger->name == "Crown's Ledger" && ledger->method == OpenMethod::PapyrusRoute &&
                  ledger->route == "BHKSCrownsLedger" && ledger->relay.empty() && CheckedByLauncher(*ledger),
              "it's named Crown's Ledger, opens through its route with no [RelayKeys] key, and the launcher checks it (no menu to watch)");
        check(skipped.size() == 4 && skipped[0].find("Magelight folder OGaze") == 0, "and it's no longer among the folders left out");
        check(RouteSummary(merged).find(" | BHKSCrownsLedger (BecomeKingofSkyrimTNG.esp): Crown's Ledger = the key in BHKSCrownsLedgerQuest.OpenKey "
                                        "(Magelight view BHKSCrownsLedger/ledger-v3)") != std::string::npos,
              "the load log says the ledger opens with the key in its quest's OpenKey, on its Magelight view");
        check(RouteAbsences(merged, { "Devotion", "BHKSCrownsLedger" }, live.routes).empty(), "nothing is missing from the self-test");

        Entry kingNamed = folder("BHKSCrownsLedger"); kingNamed.where = "Magelight folder"; kingNamed.name = "The King's Book";
        merged = Merge({}, { kingNamed }, {}, live);
        check(merged.size() == 1 && merged[0].name == "The King's Book", "a name the folder already has (a dovahmenu.json's) is kept");
        live.routes = { "devotion" };

        skipped.clear();
        Entry homeKey = folder("Gaze"); homeKey.relay = *Keys::ParseChord("Home"); homeKey.method = OpenMethod::RelayKey;
        Merge({ reg2("Sleeping", 9, false) }, {}, { homeKey }, live, &skipped);
        check(skipped.size() == 2 && skipped[0].find("Sleeping (registered): its mod has switched it off") == 0 &&
                  skipped[1].find("its key Home is one DovahMenu won't press") != std::string::npos,
              "a switched-off registration and a refused key are reported with their own reasons");

        skipped.clear();
        std::vector<std::string> scanLog;
        ScanPrisma(std::filesystem::path("tests") / "menu" / "fixtures" / "Data" / "PrismaUI" / "views", &scanLog, &skipped);
        check(skipped.size() == 1 && skipped[0] == "PrismaUI view Secret: its dovahmenu.json says hidden",
              "a folder its own dovahmenu.json hides is named too");
    }

    int binding=1, disk=1;
    auto result = CommitSetting([&]{binding=2;return true;},[&]{return false;},[&]{binding=1;return true;});
    check(result==CommitResult::WriteFailed && binding==1 && disk==1, "write failure restores live binding and leaves stored setting alone");
    result = CommitSetting([]{return false;},[&]{disk=2;return true;},[]{return true;});
    check(result==CommitResult::BindFailed && disk==1, "refused binding never changes disk");
    result = CommitSetting([]{return true;},[]{return false;},[]{return false;});
    check(result==CommitResult::RollbackFailed, "rollback failure is distinguishable");

    check(Locale::FromGame("JAPANESE")=="ja" && Locale::FromGame("schinese")=="zh-CN" && Locale::FromGame("unknown")=="en", "game-language resolution and fallback");
    check(Locale::Known("tr") && !Locale::Known("../../bad"), "locale whitelist rejects paths");
    check(Locale::Text(Json::Object{{"greeting","Hello"}},Json::Object{},"greeting")=="Hello", "missing translation falls back per key");
    const auto folder = std::filesystem::temp_directory_path() / "dovahmenu-core-regressions";
    std::filesystem::create_directories(folder);
    const auto file = folder / "settings.ini";
    check(AtomicWrite(file,"old"), "atomic initial write");
    check(AtomicWrite(file,"new"), "atomic replacement");
    std::ifstream input(file); std::string text; input >> text; input.close();
    check(text=="new", "completed replacement contains the whole new value");
    const auto blocked = folder / "directory"; std::filesystem::create_directory(blocked);
    check(!AtomicWrite(blocked,"bad") && std::filesystem::is_directory(blocked), "failed replacement preserves its existing target");
    std::filesystem::remove(file); std::filesystem::remove(blocked); std::filesystem::remove(folder);
    return failures;
}
