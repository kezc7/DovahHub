#include "Harness.h"
#include "Saves.h"

#include <vector>

#include "core/LetterText.h"
#include "core/Mail.h"
#include "core/SaveCycle.h"

using namespace keepsakes;

namespace
{
    // one feature: what it knows of the playthrough, forgotten and made ready as Saves.cpp does
    struct Feature
    {
        std::vector<int> known;
        bool             ready = false;
        int              readyRuns = 0;
    };

    void Wire(savecycle::Cycle& a_cycle, Feature& a_feature)
    {
        a_cycle.OnForget([&] {
            a_feature.known.clear();
            a_feature.ready = false;
        });
        a_cycle.OnReady([&] {
            a_feature.ready = true;
            ++a_feature.readyRuns;
        });
    }

    // a load as the game and SKSE run it: "loading", SKSE's revert, the co-save's records (when there are any), "loaded"
    void Load(savecycle::Cycle& a_cycle, Feature& a_feature, const std::vector<int>* a_records, bool a_ok = true)
    {
        a_cycle.Forget();
        a_cycle.Forget();
        if (a_records) {
            a_feature.known = *a_records;
            a_cycle.CoSaveRead();
        }
        a_cycle.Loaded(a_ok);
    }
}

TEST("save cycle: load A, change it, load B: B has nothing of A")
{
    savecycle::Cycle c;
    Feature          f;
    Wire(c, f);
    const std::vector<int> a{ 1, 2, 3 }, b{ 7 };
    Load(c, f, &a);
    CHECK(f.ready && f.readyRuns == 1 && c.HadCoSave());
    f.known.push_back(4);  // played on in A
    Load(c, f, &b);
    CHECK(f.known == b);
    CHECK(f.ready && f.readyRuns == 2);
}

TEST("save cycle: a save without Keepsakes data starts empty and still ready")
{
    savecycle::Cycle c;
    Feature          f;
    Wire(c, f);
    const std::vector<int> a{ 1, 2 };
    Load(c, f, &a);
    Load(c, f, nullptr);
    CHECK(f.known.empty());
    CHECK(f.ready && c.Ready() && f.readyRuns == 2);
    CHECK(!c.HadCoSave());
}

TEST("save cycle: a new game in the middle of one starts empty and ready")
{
    savecycle::Cycle c;
    Feature          f;
    Wire(c, f);
    const std::vector<int> a{ 5 };
    Load(c, f, &a);
    f.known.push_back(6);
    c.NewGame();
    CHECK(f.known.empty());
    CHECK(f.ready && f.readyRuns == 2 && !c.HadCoSave() && c.IsNewGame());
    // and back from the main menu into A: A's own records, nothing of the new game
    f.known.push_back(9);
    Load(c, f, &a);
    CHECK(f.known == a && !c.IsNewGame());
}

TEST("save cycle: ready runs once a load, and not at all when the load failed")
{
    savecycle::Cycle c;
    Feature          f;
    Wire(c, f);
    const std::vector<int> a{ 1 };
    Load(c, f, &a);
    CHECK(f.readyRuns == 1);
    Load(c, f, &a, false);
    CHECK(f.readyRuns == 1 && !f.ready && !c.Ready());
    Load(c, f, nullptr);
    CHECK(f.readyRuns == 2 && !c.HadCoSave());
}

TEST("save cycle: a letter book never keeps another save's sender")
{
    mail::Mail m;
    mail::Letter l;
    l.trigger = mail::Trigger::Married;
    l.key = "married:x";
    l.fromName = "Ysolda";
    CHECK(m.Queue(l, 1.0));
    const auto id = m.All().front().id;
    m.MarkSent(id, 3, 1.0);
    CHECK(mail::BookName(m.ForBook(3), "en") == "A letter from Ysolda");
    CHECK(mail::BookName(m.ForBook(4), "en") == "Sealed letter");
    m.Clear();  // another save loads
    CHECK(m.ForBook(3) == nullptr);
    CHECK(mail::BookName(m.ForBook(3), "en") == "Sealed letter");
    CHECK(mail::BookName(nullptr, "de") == "Versiegelter Brief");
}

TEST("save cycle: records put back run the ready listeners again, only in a ready save")
{
    savecycle::Cycle c;
    Feature          f;
    Wire(c, f);
    c.Again();  // nothing loaded yet
    CHECK(f.readyRuns == 0);
    const std::vector<int> a{ 1 };
    Load(c, f, &a);
    c.Again();
    CHECK(f.readyRuns == 2 && f.ready && f.known == a);
    c.Forget();  // another save is loading
    c.Again();
    CHECK(f.readyRuns == 2 && !f.ready);
}

TEST("mixed save: prefer complete standalone progress or leave a clean slate for the Hub backup")
{
    using namespace keepsakes::saves;
    std::uint8_t first = 0, second = 0;
    const auto make = [](std::uint32_t type, std::uint8_t& value) {
        return Section{ type, 1, [&] { return std::vector<std::uint8_t>{ value }; },
            [&](const auto& bytes, auto) { if (bytes.size() != 1) return false; value = bytes.front(); return true; },
            [&] { value = 0; } };
    };
    std::vector<Section> tables{ make(1, first), make(2, second) };
    tables.front().countsAsHistory = false;
    Snapshot old{ { { 1, 1, { 7 } } } };
    CHECK(!TryStandalone(tables, old));
    CHECK(!first && !second);
    old.records.push_back({ 2, 1, {} });
    CHECK(!TryStandalone(tables, old));
    CHECK(!first && !second);
    old.records[0].bytes = { 0 };
    old.records[1].bytes = { 0 };
    CHECK(!TryStandalone(tables, old));
    old.records[0].bytes = { 9 };  // background polling alone must leave the backup intact
    CHECK(!TryStandalone(tables, old));
    CHECK(!first && !second);
    old.records[0].bytes = { 0 };
    old.records[1].bytes = { 8 };
    CHECK(TryStandalone(tables, old));
    CHECK(!first && second == 8);
}
