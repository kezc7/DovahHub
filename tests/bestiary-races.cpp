// DHUB-72: DovahDamage's per-race records for the Bestiary (src/BestiaryRaces.h): parsing GetRacesJson, naming each
// race as the game does, and adding together races that share a name. Built with DovahHub and run after every build
// (xmake target dhub-test-bestiary-races).
#include "BestiaryRaces.h"

#include <cstdlib>
#include <iostream>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

using namespace DovahHub::BestiaryRaces;

int main()
{
    // DovahDamage's documented row.
    auto rows = Parse(R"([{"formId":1234,"name":"Draugr","kills":12,"dealt":3400.0,"taken":610.0,"hits":88,"biggestHit":96.0,
                          "firstKillDate":"4E201-08-17","lastSeenDays":14.2}])");
    CHECK(rows.size() == 1);
    CHECK(rows[0].formId == 1234 && rows[0].name == "Draugr" && rows[0].kills == 12 && rows[0].hits == 88);
    CHECK(rows[0].dealt == 3400.0 && rows[0].taken == 610.0 && rows[0].biggestHit == 96.0 && rows[0].firstKillDate == "4E201-08-17");

    // Off the game thread DovahDamage answers "[]"; anything that isn't a list is nothing.
    CHECK(Parse("[]").empty() && Parse("").empty() && Parse("{}").empty() && Parse("not json").empty());
    // Bad rows are skipped, bad numbers count as 0, a bad date is left out.
    rows = Parse(R"([1, {"name":"no id"}, {"formId":0}, {"formId":-5}, {"formId":7,"kills":-3,"dealt":"lots","biggestHit":-2.5,
                     "firstKillDate":"yesterday"}])");
    CHECK(rows.size() == 1 && rows[0].formId == 7 && rows[0].kills == 0 && rows[0].dealt == 0.0 && rows[0].biggestHit == 0.0 && rows[0].firstKillDate.empty());

    // Names come from the game; DovahDamage's name only when the race isn't found. Races sharing a name add up.
    rows = Parse(R"([{"formId":1,"name":"Draugr","kills":10,"hits":40,"dealt":1000,"taken":100,"biggestHit":80,"firstKillDate":"4E201-08-20"},
                     {"formId":2,"name":"DraugrMagicRace","kills":5,"hits":20,"dealt":500,"taken":50,"biggestHit":120,"firstKillDate":"4E201-08-17"},
                     {"formId":3,"name":"Wolf","kills":3,"hits":6,"dealt":90,"taken":30,"biggestHit":40,"firstKillDate":"4E201-11-02"},
                     {"formId":4,"name":"Dragon","kills":1,"hits":30,"dealt":3000,"taken":900,"biggestHit":200}])");
    const auto names = ByName(rows, [](std::uint32_t id) -> std::string { return id == 1 || id == 2 ? "Draugr" : id == 3 ? "Wolf" : ""; });
    CHECK(names.size() == 3);
    const auto& draugr = names.at("Draugr");
    CHECK(draugr.kills == 15 && draugr.hits == 60 && draugr.dealt == 1500 && draugr.taken == 150);
    CHECK(draugr.biggestHit == 120 && draugr.firstKillDate == "4E201-08-17");
    CHECK(names.at("Dragon").kills == 1 && names.at("Dragon").firstKillDate.empty());  // DovahDamage's name, the race unknown
    CHECK(names.at("Wolf").firstKillDate == "4E201-11-02");

    // Dates by year, month, then day (not as text).
    CHECK(Earlier("4E201-08-17", "4E201-11-02") && Earlier("4E201-9-30", "4E201-10-01") && Earlier("4E201-12-31", "4E202-01-01"));
    CHECK(!Earlier("4E202-01-01", "4E201-12-31") && !Earlier("4E201-08-17", "4E201-08-17"));

    // What the page gets.
    const auto json = ToJson(draugr);
    CHECK(json["kills"] == 15 && json["hits"] == 60 && json["dealt"] == 1500.0 && json["biggestHit"] == 120.0 && json["firstKillDate"] == "4E201-08-17");
    CHECK(ToJson(Record{ 1, "x", 1, 1, 10.4, 10.6, 3.5, "" })["dealt"] == 10.0);

    std::cout << "PASS bestiary races: DovahDamage's records parsed safely, named as the game names them, shared names added up" << std::endl;
    return 0;
}
