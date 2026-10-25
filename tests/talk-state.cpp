#include "TalkState.h"
#include <cassert>
#include <iostream>
using namespace DovahHub::Talk;
int main()
{
    Store store;
    const std::string lucien = "Lucien.esp|005900";
    assert(store.Add(lucien, "Lucien Flavius", 131, "Day 131", "Riverwood", "You look like someone who could use a guide.", "conversation"));
    assert(store.Add(lucien, "Lucien Flavius", 188, "Day 188", "Morthal", "There's a ruin north of Morthal the old maps don't name.", "rumour"));
    // The same words again only count again.
    assert(store.Add(lucien, "Lucien Flavius", 190, "Day 190", "Morthal", "There's a ruin north of Morthal the old maps don't name.", "rumour"));
    auto view = store.View(lucien);
    assert(view["total"] == 2 && view["lines"][0]["count"] == 2 && view["first"]["place"] == "Riverwood");
    assert(view["kinds"]["rumour"] == 1 && view["kinds"]["conversation"] == 1);
    // Unknown kinds, blank lines and empty keys are refused.
    assert(!store.Add(lucien, "", 1, "", "", "Ugh!", "combat") && !store.Add(lucien, "", 1, "", "", "   ", "conversation") && !store.Add("", "x", 1, "", "", "Hi", "greeting"));
    // Idle chatter is capped separately.
    for (int i = 0; i < 40; ++i) store.Add(lucien, "", 200 + i, "", "", "Nice weather " + std::to_string(i), "chatter");
    assert(store.View(lucien)["kinds"]["chatter"] == kMaxChatter);
    // Lines are capped, and the first words stay.
    for (int i = 0; i < 200; ++i) store.Add(lucien, "", 300 + i, "", "", "Line " + std::to_string(i), "conversation");
    assert(store.people.at(lucien).lines.size() == kMaxLines && store.people.at(lucien).lines.front().place == "Riverwood");
    // Long text is clipped on a character boundary.
    std::string longText(700, 'a'); longText += "\xC3\xA9";
    store.Add("Skyrim.esm|013BAB", "Ysolda", 10, "", "", longText, "greeting");
    assert(store.people.at("Skyrim.esm|013BAB").lines.front().text.size() == kMaxText);
    // Round trip.
    const auto text = store.Encode();
    Store loaded;
    assert(loaded.Decode(text) && loaded.Encode() == text);
    assert(!loaded.Decode("{\"v\":9}") && loaded.Encode() == text);
    // Quotes: a quest's line, the last one said by the event, else the first after.
    Store quotes;
    assert(quotes.Add("Skyrim.esm|0xA", "Farengar", 2.0, "Day 2", "Dragonsreach", "Fetch me the Dragonstone.", "quest", "Skyrim.esm|0xQ"));
    assert(quotes.Add("Skyrim.esm|0xA", "Farengar", 2.5, "Day 2", "Dragonsreach", "You have it? Splendid.", "quest", "Skyrim.esm|0xQ"));
    assert(quotes.Add("Skyrim.esm|0xB", "Hrongar", 2.1, "Day 2", "Dragonsreach", "Not this one.", "quest", "Skyrim.esm|0xOther"));
    assert(quotes.Quote("Skyrim.esm|0xQ", 2.02)["text"] == "Fetch me the Dragonstone." && quotes.Quote("Skyrim.esm|0xQ", 2.02)["speaker"] == "Farengar");
    assert(quotes.Quote("Skyrim.esm|0xQ", 3.0)["text"] == "You have it? Splendid.");
    assert(quotes.Quote("Skyrim.esm|0xQ", 1.0)["text"] == "Fetch me the Dragonstone.");
    assert(quotes.Quote("Skyrim.esm|0xNone", 2.0).is_null() && quotes.Quote("", 2.0).is_null());
    Store quoted;
    assert(quoted.Decode(quotes.Encode()) && quoted.Quote("Skyrim.esm|0xQ", 3.0)["text"] == "You have it? Splendid.");
    std::cout << "PASS talk: lines kept per person, repeats counted, bad kinds/blank/empty refused, chatter cap, line cap keeps first words, clipping, co-save round trip, quest quotes\n";
}
