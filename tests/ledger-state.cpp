// DHUB-104/105/106: the Ledger's rules (src/LedgerState.h): classifying a gold change by what the game was doing, one
// entry per barter session, rolling old entries into daily totals, the page's view (range, category, totals, the
// balance by day, marks, this session), Your Story moments, a sibling's label, and the co-save. Never Skyrim proof.
// Build: xmake build dhub-test-ledger-state (runs it).
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "LedgerState.h"

using namespace DovahHub::Ledger;

namespace
{
    Change At(double days, std::int64_t amount, std::int64_t balance, std::uint32_t flags, const char* who = "", std::vector<ItemMove> items = {})
    {
        return { days, amount, balance, flags, "Whiterun", who, std::move(items) };
    }
}

int main()
{
    // What the game was doing decides the category.
    CHECK(Classify(kBarter, 50) == "trade" && Classify(kBarter, -50) == "trade");
    CHECK(Classify(kTraining, -60) == "training" && Classify(kTraining | kDialogue, -60) == "training");
    CHECK(Classify(kContainer, 12) == "loot" && Classify(kContainer, -100) == "stashed");
    CHECK(Classify(kWorld, 7) == "found");
    CHECK(Classify(kQuest | kDialogue, 500) == "reward" && Classify(kDialogue, -100) == "payment");
    CHECK(Classify(kDialogue | kBounty, -40) == "fines" && Classify(kBounty | kBarter, -40) == "fines");
    CHECK(Classify(0, 5) == "other");
    std::cout << "PASS a change is classified by what the game was doing: trade, training, loot, found, reward, payment, fines, other" << std::endl;

    // One barter session with one merchant is one entry: net gold, items sold and bought, the best sale.
    State state;
    state.session = 1;
    Add(state, At(10.000, 120, 220, kBarter, "Belethor", { { "Iron Sword", 1, 25, false } }));
    Add(state, At(10.001, 270, 490, kBarter, "Belethor", { { "Dwarven Bow", 1, 270, false } }));
    Add(state, At(10.002, -60, 430, kBarter, "Belethor", { { "Steel Arrow", 20, 60, true } }));
    CHECK(state.entries.size() == 1 && state.entries[0].open && state.entries[0].amount == 330 && state.entries[0].sold == 2 && state.entries[0].bought == 20);
    CHECK(state.entries[0].bestName == "Dwarven Bow" && state.entries[0].bestValue == 270 && state.entries[0].balance == 430);
    // Another merchant, or the menu closing, finishes it.
    Add(state, At(10.003, 30, 460, kBarter, "Adrianne", { { "Iron Dagger", 1, 30, false } }));
    CHECK(state.entries.size() == 2 && !state.entries[0].open && state.entries[1].open && state.entries[1].who == "Adrianne");
    CloseOpen(state);
    CHECK(!state.entries[1].open);
    // A barter a long while later is a new entry, even with the same merchant.
    Add(state, At(10.5, 10, 470, kBarter, "Adrianne"));
    CHECK(state.entries.size() == 3);
    CloseOpen(state);
    std::cout << "PASS one barter session with one merchant is one entry: net gold, items sold and bought, the best sale" << std::endl;

    // Your Story: the first 10,000 and 100,000, and a new biggest purchase (from 1,000 gold).
    auto moments = Add(state, At(11, 9600, 10070, kQuest));
    CHECK(moments.size() == 1 && moments[0].kind == "achieved" && moments[0].key == "ledger:gold:10000" && state.records.passed10k);
    CHECK(Add(state, At(11.1, 5, 10075, 0)).empty());  // only once
    Add(state, At(12, -1500, 8575, kBarter, "Belethor", { { "Glass Sword", 1, 1500, true } }));
    moments = CloseOpen(state);
    CHECK(moments.size() == 1 && moments[0].kind == "acquired" && moments[0].subject == "Glass Sword" && moments[0].value == 1500 && state.records.biggestPurchase == 1500);
    // A cheaper later purchase in the same open barter keeps the dearest item's name.
    {
        State multi;
        Add(multi, At(12.0, -1500, 8500, kBarter, "Belethor", { { "Glass Sword", 1, 1500, true } }));
        Add(multi, At(12.001, -20, 8480, kBarter, "Belethor", { { "Apple", 2, 20, true } }));
        const auto m = CloseOpen(multi);
        CHECK(m.size() == 1 && m[0].subject == "Glass Sword" && m[0].value == 1520 && multi.entries[0].note == "Glass Sword");
    }
    Add(state, At(12.5, -1200, 7375, kBarter, "Belethor", { { "Elven Armor", 1, 1200, true } }));
    CHECK(CloseOpen(state).empty());  // smaller than the record
    Add(state, At(12.6, -400, 6975, kBarter, "Belethor", { { "Steel Plate", 1, 400, true } }));
    CHECK(CloseOpen(state).empty());
    moments = Add(state, At(13, 100000, 106975, kQuest));
    CHECK(moments.size() == 1 && moments[0].key == "ledger:gold:100000");
    std::cout << "PASS Your Story: the first 10,000 and 100,000 once each, and a new biggest purchase from 1,000 gold" << std::endl;

    // The page's view: newest first, a category filter, the totals by category, the balance by game day, marks.
    auto view = Query(state, "all", "", 13.0, 50, 0);
    CHECK(view["rows"].size() == state.entries.size() && view["rows"][0]["amount"] == 100000);
    CHECK(view["totals"]["trade"]["income"].get<std::int64_t>() == 330 + 30 + 10 && view["totals"]["trade"]["spending"].get<std::int64_t>() == 1500 + 1200 + 400);
    CHECK(view["totals"]["reward"]["income"].get<std::int64_t>() == 9600 + 100000 && view["counts"]["trade"] == 6);
    CHECK(view["balance"].size() == 4 && view["balance"].back()[0] == 13 && view["balance"].back()[1] == 106975);
    CHECK(view["marks"].size() >= 1 && view["marks"].back()["amount"] == 100000);
    auto trade = Query(state, "all", "trade", 13.0, 2, 1);
    CHECK(trade["matched"] == 6 && trade["rows"].size() == 2 && trade["rows"][0]["category"] == "trade");
    // A week is seven game days; a session is this load's entries only.
    state.session = 2;
    Add(state, At(30, 25, 107000, kWorld));
    CHECK(Query(state, "week", "", 30.0, 50, 0)["rows"].size() == 1 && Query(state, "session", "", 30.0, 50, 0)["rows"].size() == 1);
    auto sessionView = Query(state, "session", "", 30.0, 50, 0);
    CHECK(sessionView["session"]["earned"] == 25 && sessionView["session"]["spent"] == 0);
    state.session = 1;
    CHECK(Query(state, "session", "", 30.0, 50, 0)["session"]["bestName"] == "Dwarven Bow");
    state.session = 2;
    std::cout << "PASS the page's view: newest first, the category filter, totals, the balance by day, marks, the week and this session" << std::endl;

    // Rolling up: entries older than the kept days become daily totals; the totals and the balance stay.
    const auto before = Query(state, "all", "", 30.0, 50, 0);
    state.settings.keepDays = 10;
    RollUp(state, 30.0);
    CHECK(state.entries.size() == 1 && !state.daily.empty() && state.daily.back().balance == 106975);
    const auto after = Query(state, "all", "", 30.0, 50, 0);
    CHECK(after["totals"] == before["totals"] && after["balance"].back() == before["balance"].back() && after["rows"].size() == 1);
    // Off: nothing is recorded.
    state.settings.enabled = false;
    Add(state, At(31, 5, 107005, 0));
    CHECK(state.entries.size() == 1);
    state.settings.enabled = true;
    std::cout << "PASS old entries roll up into daily totals with the same totals and balance; off records nothing" << std::endl;

    // DHUB-106: a sibling labels the gold change it caused; with no matching change, it's an asset note.
    Add(state, At(40, -1000, 106000, 0));
    CHECK(Label(state, "stable", "horses", "Bought Frost", "horse:Skyrim.esm|0x109C5", -1000, 40.0005));
    CHECK(state.entries.back().category == "horses" && state.entries.back().module == "stable" && state.entries.back().note == "Bought Frost");
    CHECK(!Label(state, "stable", "horses", "Bought Frost again", "", -1000, 40.0006));  // already labelled: a note
    CHECK(!Label(state, "stable", "horses", "Shadowmere's foal", "foal:1", 0, 41) && state.notes.size() == 2 && state.notes.back().note == "Shadowmere's foal");
    Add(state, At(50, -300, 105700, 0));
    CHECK(!Label(state, "works", "credits", "Reclaim", "", -300, 50.5));  // too late to be that change
    std::cout << "PASS a sibling's entry labels the matching gold change within a moment; otherwise it is kept for Assets" << std::endl;

    // DHUB-107: a run from going in to coming out. The haul: gold found, plus the value carried out, less what was spent
    // trading in the game day before going in. Several cells are one run; nothing to show isn't kept.
    {
        State runs;
        runs.session = 1;
        Add(runs, At(100.0, -300, 700, kBarter, "Belethor", { { "Potion of Healing", 5, 300, true } }));
        CloseOpen(runs);
        Add(runs, At(99.0, -999, 400, kBarter, "Earlier", {}));  // over a day before: not counted
        CloseOpen(runs);
        BeginRun(runs, "Bleak Falls Barrow", 100.5, 700, 2000);
        BeginRun(runs, "Bleak Falls Sanctum", 100.6, 900, 2100);  // a second cell: the same run
        CHECK(runs.inRun && runs.open.place == "Bleak Falls Barrow" && runs.open.boughtBefore == 300);
        CHECK(EndRun(runs, 100.8, 1112, 2700, true) && !runs.inRun && runs.runs.size() == 1);
        CHECK(runs.runs[0].Haul() == (1112 - 700) + (2700 - 2000) - 300 && runs.runs[0].cleared);
        BeginRun(runs, "Embershard Mine", 101.0, 1112, 2700);
        CHECK(!EndRun(runs, 101.0001, 1112, 2700, false) && runs.runs.size() == 1);  // in and out, nothing to show
        CHECK(!EndRun(runs, 102, 1, 1, false));  // not in a run
        BeginRun(runs, "Embershard Mine", 103.0, 1112, 2700);
        CHECK(EndRun(runs, 103.2, 1600, 2700, false));
        const auto view = Query(runs, "all", "", 104.0, 10, 0);
        CHECK(view["hauls"].size() == 2 && view["hauls"][0]["place"] == "Bleak Falls Barrow" && view["hauls"][0]["haul"] == 812 && view["hauls"][1]["haul"] == 488);
        CHECK(view["hauls"][0]["found"] == 412 && view["hauls"][0]["carried"] == 700 && view["hauls"][0]["bought"] == 300);
        State back;
        CHECK(Decode(Encode(runs), back) && back.runs.size() == 2 && back.runs[1].place == "Embershard Mine");
        for (int i = 0; i < 70; ++i) {
            BeginRun(runs, "Cave " + std::to_string(i), 200 + i, 0, 0);
            EndRun(runs, 200.5 + i, 10, 0, false);
        }
        CHECK(runs.runs.size() == kMaxRuns);

        // DHUB-111: a save and load inside the dungeon carries on with the run under way.
        BeginRun(runs, "Bleak Falls Barrow", 300.0, 500, 1000);
        runs.open.locationKey = "Skyrim.esm|0001A2B3";
        State midRun;
        CHECK(Decode(Encode(runs), midRun) && midRun.inRun && midRun.open.place == "Bleak Falls Barrow" && midRun.open.start == 300.0 &&
              midRun.open.goldIn == 500 && midRun.open.valueIn == 1000 && midRun.open.boughtBefore == runs.open.boughtBefore && midRun.open.locationKey == "Skyrim.esm|0001A2B3");
        CHECK(Encode(midRun) == Encode(runs));
        const auto before = midRun.runs.size();
        CHECK(EndRun(midRun, 300.4, 900, 1200, true) && midRun.runs.size() == before && midRun.runs.back().Haul() == 400 + 200 - midRun.runs.back().boughtBefore);
        // Saved outside a run: none open after the load. A record from 0.99.0 or before has no "openRun": none open either.
        State outside;
        CHECK(Decode(Encode(midRun), outside) && !outside.inRun);
        auto old = nlohmann::json::parse(Encode(runs));
        old.erase("openRun");
        State fromOld;
        CHECK(Decode(old.dump(), fromOld) && !fromOld.inRun && fromOld.runs.size() == runs.runs.size());
    }
    std::cout << "PASS a run: gold found plus value carried out, less a day's trading before; several cells one run; best hauls; a run under way survives a save and load" << std::endl;

    // The co-save round trip; a malformed record changes nothing.
    const auto text = Encode(state);
    State loaded;
    CHECK(Decode(text, loaded) && Encode(loaded) == text && loaded.records.passed100k && loaded.daily.size() == state.daily.size());
    State untouched = loaded;
    for (const auto& bad : { std::string("{"), std::string(R"({"nextId":1,"entries":[],"daily":[]})"),
                             std::string(R"({"nextId":1,"entries":[{"id":3,"days":1,"amount":1,"balance":1,"category":"x"}],"daily":[],"settings":{},"records":{}})"),
                             std::string(R"({"nextId":9,"entries":[{"id":3,"days":-1,"amount":1,"balance":1,"category":"x"}],"daily":[],"settings":{},"records":{}})") }) {
        CHECK(!Decode(bad, loaded));
    }
    CHECK(Encode(loaded) == Encode(untouched));
    std::cout << "PASS the co-save round trip, and a malformed record changes nothing" << std::endl;

    // DHUB-256: ledger text is cut on a whole UTF-8 character, never inside one (a split one is saved as U+FFFD).
    {
        State cut;
        const std::string e = "\xC3\xA9";
        CHECK(!Label(cut, "stable", "horses", std::string(119, 'n') + e + "z", std::string(119, 'k') + e, 0, 1));
        CHECK(cut.notes.size() == 1 && cut.notes[0].note == std::string(119, 'n') && cut.notes[0].key == std::string(119, 'k'));
        Add(cut, At(2, 50, 50, kBarter, (std::string(119, 'w') + e).c_str(), { { std::string(119, 'i') + e, 1, 50, false } }));
        CHECK(cut.entries.size() == 1 && cut.entries[0].who == std::string(119, 'w') && cut.entries[0].bestName == std::string(119, 'i'));
        auto saved = nlohmann::json::parse(Encode(cut));
        saved["entries"][0]["who"] = std::string(119, 'w') + e + "x";  // 122 bytes: the cut at 120 falls inside the character
        saved["notes"][0]["note"] = std::string(118, 'n') + "\xE9\xBE\x8D";
        State back;
        CHECK(Decode(saved.dump(), back) && back.entries[0].who == std::string(119, 'w') && back.notes[0].note == std::string(118, 'n'));
        CHECK(Encode(back).find("\xEF\xBF\xBD") == std::string::npos);
    }
    std::cout << "PASS ledger text is cut on a whole UTF-8 character" << std::endl;
    return 0;
}
