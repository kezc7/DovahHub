#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "TogetherState.h"
#include <iostream>
using namespace DovahHub::Together;
int main()
{
    Store store;
    const auto at = [](double days, std::string place = "Whiterun") { return Now{ days, "Day " + std::to_string(static_cast<int>(days)), place }; };
    // Serana joins on day 10: a "met" moment, no time yet.
    store.Tick(at(10, "Dimhollow Crypt"), { { "Dawnguard.esm|002B6C", "Serana" } });
    auto view = store.View("Dawnguard.esm|002B6C");
    CHECK(view["since"]["place"] == "Dimhollow Crypt" && view["daysTogether"] == 0 && view["moments"].size() == 1 && view["moments"][0]["first"] == true);
    // Two and a half days later, still with you.
    store.Tick(at(12.5), { { "Dawnguard.esm|002B6C", "Serana" } });
    CHECK(store.View("Dawnguard.esm|002B6C")["daysTogether"] == 2);
    // A jump longer than kMaxStep is not counted.
    store.Tick(at(60), { { "Dawnguard.esm|002B6C", "Serana" } });
    CHECK(store.View("Dawnguard.esm|002B6C")["daysTogether"] == 2);
    // Inigo joins; both fight a dragon; only the party counts it.
    store.Tick(at(61), { { "Dawnguard.esm|002B6C", "Serana" }, { "Inigo.esp|000D62", "Inigo" } });
    store.Kill(at(61), "Nahagliiv", "Dragon", true);
    store.Kill(at(61), "Draugr Wight", "Draugr", false);
    store.Kill(at(61), "Draugr Scourge", "Draugr", false);
    view = store.View("Inigo.esp|000D62");
    CHECK(view["foes"] == 3 && view["dragons"] == 1 && view["mostFought"]["name"] == "Draugr" && view["mostFought"]["count"] == 2);
    CHECK(view["moments"][0]["kind"] == "dragon" && view["moments"][0]["first"] == true);
    store.Kill(at(62), "Odahviing", "Dragon", true);
    CHECK(store.View("Inigo.esp|000D62")["moments"][0]["first"] == false);
    // Serana leaves; quests and places after that are Inigo's only.
    store.Tick(at(63), { { "Inigo.esp|000D62", "Inigo" } });
    store.Quest(at(63), "Bloodline");
    store.Discover(at(63), "Forebears' Holdout", true);
    store.Visit("Riverwood"); store.Visit("Riverwood"); store.Visit("Whiterun");
    CHECK(store.View("Inigo.esp|000D62")["quests"] == 1 && store.View("Inigo.esp|000D62")["places"] == 1);
    CHECK(store.View("Inigo.esp|000D62")["favouritePlace"]["name"] == "Riverwood");
    CHECK(store.View("Dawnguard.esm|002B6C")["quests"] == 0);
    // Gifts to someone not with you are ignored; gifts within an hour merge.
    store.Gift(at(63), "Dawnguard.esm|002B6C", "Amulet of Talos", 1);
    CHECK(store.View("Dawnguard.esm|002B6C")["gifts"] == 0);
    store.Gift(at(63.0), "Inigo.esp|000D62", "Amulet of Talos", 1);
    store.Gift(at(63.01), "Inigo.esp|000D62", "Sweetroll", 3);
    view = store.View("Inigo.esp|000D62");
    CHECK(view["gifts"] == 4 && view["moments"][0]["text"] == "You gave them Amulet of Talos, Sweetroll (3)");
    // Serana back after more than a day away: "again", not a new meeting.
    store.Tick(at(70), { { "Inigo.esp|000D62", "Inigo" }, { "Dawnguard.esm|002B6C", "Serana" } });
    CHECK(store.View("Dawnguard.esm|002B6C")["moments"][0]["kind"] == "rejoined");
    // Moments are capped, and the first meeting is kept.
    for (int i = 0; i < 300; ++i) store.Gift(at(80 + i), "Inigo.esp|000D62", "Arrow", 1);
    const auto inigo = store.companions.at("Inigo.esp|000D62");
    CHECK(inigo.moments.size() == kMaxMoments && inigo.moments.front().kind == "met");
    // Round trip through the co-save text.
    const auto text = store.Encode();
    Store loaded;
    CHECK(loaded.Decode(text));
    CHECK(loaded.Encode() == text);
    CHECK(loaded.View("Inigo.esp|000D62")["gifts"] == store.View("Inigo.esp|000D62")["gifts"]);
    // Bad records are refused and leave the store as it was.
    CHECK(!loaded.Decode("not json") && !loaded.Decode("{\"v\":2,\"c\":[]}") && loaded.Encode() == text);
    // Scene quests recorded before only real quests counted: their moments go, the count drops by
    // one each, the "first quest" mark moves to the next real one, and other moments stay.
    {
        Store scenes;
        scenes.Tick(at(100, "Riften"), { { "Sally.esp|000801", "Sally" } });
        scenes.Quest(at(101), "Riften Scripted Scene Keep");
        scenes.Quest(at(102), "Myrwatch");
        scenes.Quest(at(103), "Riften Scripted Scene - Bee and Barb");
        scenes.Discover(at(103), "Riften", true);
        scenes.Quest(at(104), "Riften Scripted Scene Keep");
        CHECK(scenes.View("Sally.esp|000801")["quests"] == 4);
        const auto names = scenes.QuestNames();
        CHECK(names.size() == 3 && names.count("Myrwatch") && names.count("Riften Scripted Scene Keep"));
        CHECK(scenes.DropQuests({ "Riften Scripted Scene Keep", "Riften Scripted Scene - Bee and Barb" }) == 3);
        const auto& sally = scenes.companions.at("Sally.esp|000801");
        CHECK(sally.quests == 1 && sally.firstQuest);
        std::vector<std::string> kinds;
        for (const auto& m : sally.moments) kinds.push_back(m.kind + (m.first ? "*" : ""));
        CHECK((kinds == std::vector<std::string>{ "met*", "quest*", "discovery" }));
        CHECK(sally.moments[1].text == "Finished “Myrwatch” together");
        // Nothing to drop: nothing changes. Dropping the last quest clears the mark for the next one.
        CHECK(scenes.DropQuests({ "Bloodline" }) == 0 && scenes.companions.at("Sally.esp|000801").quests == 1);
        CHECK(scenes.DropQuests({ "Myrwatch" }) == 1 && !scenes.companions.at("Sally.esp|000801").firstQuest);
        scenes.Quest(at(105), "The Pursuit");
        CHECK(scenes.companions.at("Sally.esp|000801").moments.back().first);
    }
    // API review M1 (Together): a record over the cap is trimmed to fit, oldest moments first, firsts and the meeting kept.
    {
        Store big;
        const std::string words(230, 't'), place(150, 'p');
        for (int who = 0; who < kMaxCompanions; ++who) {
            const auto key = "Big.esp|" + std::to_string(who);
            big.Tick(at(1), { { key, "Companion " + std::to_string(who) } });
            auto& c = big.companions.at(key);
            for (int i = 0; i < 199; ++i) Store::Add(c, { 2.0 + i, "Day " + std::to_string(i), "place", words + std::to_string(i), place, i == 50 });
        }
        const auto before = big.Encode().size();
        CHECK(before > kMaxBytes);
        CHECK(big.TrimToFit(kMaxBytes) > 0 && big.Encode().size() <= kMaxBytes);
        for (const auto& [key, c] : big.companions) {
            CHECK(c.moments.front().kind == "met");
            CHECK(std::any_of(c.moments.begin(), c.moments.end(), [](const Moment& m) { return m.first && m.days == 52.0; }));
            CHECK(c.moments.back().days == 200.0);  // the newest stay
        }
        Store reread;
        CHECK(reread.Decode(big.Encode()) && reread.companions.size() == kMaxCompanions);
        // Under the cap, nothing goes.
        CHECK(reread.TrimToFit(kMaxBytes) == 0);
    }
    std::cout << "PASS together: a record over the co-save cap is trimmed to fit (oldest moments first; firsts, the meeting and the newest kept)\n";
    std::cout << "PASS together: scene quests dropped, meeting, time with you, long-jump guard, party-only kills/quests/places, firsts, gifts merged, rejoin, caps, co-save round trip, bad records refused\n";
}
