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
    std::cout << "PASS talk: lines kept per person, repeats counted, bad kinds/blank/empty refused, chatter cap, line cap keeps first words, clipping, co-save round trip, quest quotes\n";
}
