#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "TalkState.h"
#include <iostream>
using namespace DovahHub::Talk;
int main()
{
    Store store;
    const std::string lucien = "Lucien.esp|005900";
    CHECK(store.Add(lucien, "Lucien Flavius", 131, "Day 131", "Riverwood", "You look like someone who could use a guide.", "conversation"));
    CHECK(store.Add(lucien, "Lucien Flavius", 188, "Day 188", "Morthal", "There's a ruin north of Morthal the old maps don't name.", "rumour"));
    // The same words again only count again.
    CHECK(store.Add(lucien, "Lucien Flavius", 190, "Day 190", "Morthal", "There's a ruin north of Morthal the old maps don't name.", "rumour"));
    auto view = store.View(lucien);
    CHECK(view["total"] == 2 && view["lines"][0]["count"] == 2 && view["first"]["place"] == "Riverwood");
    CHECK(view["kinds"]["rumour"] == 1 && view["kinds"]["conversation"] == 1);
    // Unknown kinds, blank lines and empty keys are refused.
    CHECK(!store.Add(lucien, "", 1, "", "", "Ugh!", "combat") && !store.Add(lucien, "", 1, "", "", "   ", "conversation") && !store.Add("", "x", 1, "", "", "Hi", "greeting"));
    // Idle chatter is capped separately.
    for (int i = 0; i < 40; ++i) store.Add(lucien, "", 200 + i, "", "", "Nice weather " + std::to_string(i), "chatter");
    CHECK(store.View(lucien)["kinds"]["chatter"] == kMaxChatter);
    // Lines are capped, and the first words stay.
    for (int i = 0; i < 200; ++i) store.Add(lucien, "", 300 + i, "", "", "Line " + std::to_string(i), "conversation");
    CHECK(store.people.at(lucien).lines.size() == kMaxLines && store.people.at(lucien).lines.front().place == "Riverwood");
    // Long text is clipped on a character boundary.
    std::string longText(700, 'a'); longText += "\xC3\xA9";
    store.Add("Skyrim.esm|013BAB", "Ysolda", 10, "", "", longText, "greeting");
    CHECK(store.people.at("Skyrim.esm|013BAB").lines.front().text.size() == kMaxText);
    // Round trip.
    const auto text = store.Encode();
    Store loaded;
    CHECK(loaded.Decode(text) && loaded.Encode() == text);
    CHECK(!loaded.Decode("{\"v\":9}") && loaded.Encode() == text);
    // Quotes: a quest's line, the last one said by the event, else the first after.
    Store quotes;
    CHECK(quotes.Add("Skyrim.esm|0xA", "Farengar", 2.0, "Day 2", "Dragonsreach", "Fetch me the Dragonstone.", "quest", "Skyrim.esm|0xQ"));
    CHECK(quotes.Add("Skyrim.esm|0xA", "Farengar", 2.5, "Day 2", "Dragonsreach", "You have it? Splendid.", "quest", "Skyrim.esm|0xQ"));
    CHECK(quotes.Add("Skyrim.esm|0xB", "Hrongar", 2.1, "Day 2", "Dragonsreach", "Not this one.", "quest", "Skyrim.esm|0xOther"));
    CHECK(quotes.Quote("Skyrim.esm|0xQ", 2.02)["text"] == "Fetch me the Dragonstone." && quotes.Quote("Skyrim.esm|0xQ", 2.02)["speaker"] == "Farengar");
    CHECK(quotes.Quote("Skyrim.esm|0xQ", 3.0)["text"] == "You have it? Splendid.");
    CHECK(quotes.Quote("Skyrim.esm|0xQ", 1.0)["text"] == "Fetch me the Dragonstone.");
    CHECK(quotes.Quote("Skyrim.esm|0xNone", 2.0).is_null() && quotes.Quote("", 2.0).is_null());
    Store quoted;
    CHECK(quoted.Decode(quotes.Encode()) && quoted.Quote("Skyrim.esm|0xQ", 3.0)["text"] == "You have it? Splendid.");
    // API review M1: a long playthrough never makes a record over the co-save cap (which wasn't written at all, so the
    // next load had no history). 256 people x 150 lines x 600 characters would be about 9.6 MB.
    {
        Store full;
        const std::string words(560, 'w');
        for (int line = 0; line < 150; ++line) {
            for (int who = 0; who < 256; ++who) {
                const auto key = "Skyrim.esm|" + std::to_string(who);
                full.Add(key, "Person " + std::to_string(who), line * 1.0 + who * 0.001, "Day " + std::to_string(line), "Whiterun",
                    words + " " + std::to_string(line) + "/" + std::to_string(who), "conversation");
            }
            // Repeats grow a line's count; the estimate follows.
            full.Add("Skyrim.esm|0", "", line + 0.5, "", "", words + " 0/0", "conversation");
        }
        const auto encoded = full.Encode();
        CHECK(encoded.size() <= kBudget && encoded.size() <= kMaxBytes);
        CHECK(full.encodedBytes >= encoded.size() && full.encodedBytes - encoded.size() < 1024);  // an upper bound: a comma too many per person
        CHECK(full.people.size() == 256 && full.trimmed > 0);
        for (const auto& [key, person] : full.people) CHECK(!person.lines.empty() && person.lines.front().days < 1.0);  // first words stay
        // The newest lines are the ones kept.
        CHECK(full.people.at("Skyrim.esm|255").lines.back().text.ends_with(" 149/255"));
        Store again;
        CHECK(again.Decode(encoded) && again.Encode() == encoded && again.trimmed == 0);
    }
    // A record saved before the budget, larger than it but under the cap, still loads; the oldest lines go, first words stay.
    {
        Json people = Json::array();
        const std::string words(568, 'o');  // about 615 bytes a line: 28 x 120 lines is between the budget and the cap
        for (int who = 0; who < 28; ++who) {
            Json lines = Json::array();
            for (int line = 0; line < 120; ++line) lines.push_back(Json{ line * 1.0, line * 1.0, "Day", "Riften", words + std::to_string(line), "conversation", 1 });
            people.push_back({ { "k", "Old.esp|" + std::to_string(who) }, { "n", "Old " + std::to_string(who) }, { "l", std::move(lines) } });
        }
        const auto old = Json{ { "v", kVersion }, { "p", std::move(people) } }.dump();
        CHECK(old.size() > kBudget && old.size() <= kMaxBytes);
        Store older;
        CHECK(older.Decode(old) && older.people.size() == 28 && older.trimmed > 0);
        CHECK(older.Encode().size() <= kBudget);
        for (const auto& [key, person] : older.people) CHECK(person.lines.front().text.ends_with("o0") && person.lines.back().text.ends_with("o119"));
    }
    std::cout << "PASS talk: lines kept per person, repeats counted, bad kinds/blank/empty refused, chatter cap, line cap keeps first words, clipping, co-save round trip, quest quotes\n";
    std::cout << "PASS talk: a running byte budget keeps the co-save record under its cap (oldest lines go, first words stay), and an older record over the budget still loads\n";
}
