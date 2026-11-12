// DHUB-103: other mods' "now" rows (src/NowSections.h): asked at most once a second per module, served from the cache,
// a module that stops answering keeps its last rows, marked stale after 5 seconds. Never Skyrim proof.
// Build: xmake build dhub-test-now-sections (runs it).
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "NowSections.h"

using DovahHub::NowSections::Cache;
using Json = nlohmann::json;

int main()
{
    Cache cache;
    const std::map<std::string, std::string> titles{ { "stable", "Horses" }, { "works", "Sorter network" } };
    // The rate: once a second per module, each module on its own clock.
    CHECK(cache.ShouldAsk("stable", 0) && cache.ShouldAsk("works", 0));
    cache.Answer("stable", Json::parse(R"([{"label":"Frost","value":"Waiting by Riverwood"}])"), 0);
    CHECK(!cache.ShouldAsk("stable", 300) && !cache.ShouldAsk("stable", 999) && cache.ShouldAsk("stable", 1000) && cache.ShouldAsk("works", 300));
    cache.Answer("works", Json::array(), 300);  // answered with nothing: no section
    std::cout << "PASS each module is asked at most once a second, on its own clock" << std::endl;

    // Served from the cache; nothing for a module that has no rows.
    auto view = cache.View(titles, 500);
    CHECK(view.size() == 1 && view[0]["module"] == "stable" && view[0]["title"] == "Horses" && view[0]["rows"][0]["label"] == "Frost" && !view[0].contains("stale"));
    // Stops answering (null: an error or no reply): the last rows stay, marked stale after 5 seconds, with their age.
    cache.Answer("stable", Json(), 1000);
    cache.Answer("stable", Json(), 2000);
    CHECK(!cache.View(titles, 4999)[0].contains("stale"));
    view = cache.View(titles, 7000);
    CHECK(view[0]["stale"] == true && view[0]["age"] == 7 && view[0]["rows"][0]["value"] == "Waiting by Riverwood");
    // Answers again: fresh.
    cache.Answer("stable", Json::parse(R"([{"label":"Frost","value":"Stabled in Whiterun"}])"), 8000);
    view = cache.View(titles, 8100);
    CHECK(!view[0].contains("stale") && view[0]["rows"][0]["value"] == "Stabled in Whiterun");
    // A module that leaves: its rows go.
    cache.Forget("stable");
    CHECK(cache.View(titles, 8200).empty() && cache.ShouldAsk("stable", 8200));
    std::cout << "PASS rows are served from the cache, kept and marked stale after 5 s when a module stops answering" << std::endl;
    return 0;
}
