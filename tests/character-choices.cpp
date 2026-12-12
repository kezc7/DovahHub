#include "CharacterChoices.h"
#include <cstdlib>
#include <iostream>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
using namespace DovahHub::CharacterChoices;
int main() {
 State a{R"({"outfits":[{"id":1,"name":"A","items":[]}],"assignments":{"Skyrim.esm|000A2C94":1}})", "NPC\tFriend\t0\n"};
 const auto bytes = Encode(a); CHECK(bytes);
 State loaded; CHECK(Decode(*bytes,1,loaded)); CHECK(loaded.ranks==a.ranks);
 State newGame; CHECK(newGame.wardrobe=="{}" && newGame.ranks.empty());
 const auto empty = Encode(newGame); CHECK(empty);
 CHECK(Decode(*empty,1,loaded)); CHECK(loaded.wardrobe=="{}" && loaded.ranks.empty());
 CHECK(Decode(*bytes,1,loaded)); const auto previous=loaded.wardrobe;
 for (auto malformed : {"{}", "{", R"({"wardrobe":[],"ranks":""})", R"({"wardrobe":{},"ranks":3})", R"({"wardrobe":{"outfits":{}},"ranks":""})"}) {
   CHECK(!Decode(malformed,1,loaded)); CHECK(loaded.wardrobe==previous);
 }
 CHECK(!Decode(*bytes,2,loaded)); CHECK(!Decode(bytes->substr(0,bytes->size()-1),1,loaded));
 CHECK(!Encode({"{}",std::string(MaxBytes,'x')}));

 // Importing older shared choices into a save that already has some: merged, the save's own win.
 {
   const State save{R"({"nextId":3,"outfits":[{"id":1,"name":"Town","items":[{"key":"Skyrim.esm|0x1","name":"Hat"}]},{"id":2,"name":"Mine","items":[]}],)"
                    R"("assignments":{"Lydia":2},"situations":{"Lydia":{"town":1}},"hair":{"Lydia":"#111111"}})",
                    "#rank\tWives\t0\nLydia\tWives\t0\n"};
   const State legacy{R"({"nextId":4,"outfits":[{"id":1,"name":"Town","items":[{"key":"Skyrim.esm|0x1","name":"Hat"}]},{"id":3,"name":"Old","items":[{"key":"Skyrim.esm|0x2","name":"Robe"}]}],)"
                      R"("assignments":{"Lydia":1,"Serana":3},"situations":{"Lydia":{"home":3},"Serana":{"town":3,"bed":-1}},"wigs":{"Serana":{"key":"W|0x5","name":"Wig"}},"hair":{"Lydia":"#ffffff","Serana":"#222222"}})",
                      "#rank\tWives\t0\n#rank\tGuild\t0\nLydia\tFriend\t0\nSerana\tGuild\t1\n"};
   const auto merged = MergeLegacy(save, legacy);
   const auto w = nlohmann::json::parse(merged.state.wardrobe);
   // The same Town outfit isn't added twice; Old gets a new id after the save's.
   CHECK(w["outfits"].size() == 3 && w["outfits"][2]["name"] == "Old" && w["outfits"][2]["id"] == 3 && w["nextId"] == 4);
   CHECK(w["assignments"]["Lydia"] == 2 && w["assignments"]["Serana"] == 3);                  // save's Lydia kept
   CHECK(w["situations"]["Lydia"] == nlohmann::json({{"town", 1}}));                          // save's situations kept whole
   CHECK(w["situations"]["Serana"] == nlohmann::json({{"town", 3}, {"bed", -1}}));             // added, ids mapped
   CHECK(w["wigs"]["Serana"]["key"] == "W|0x5" && w["hair"]["Lydia"] == "#111111" && w["hair"]["Serana"] == "#222222");
   CHECK(merged.state.ranks == "#rank\tWives\t0\nLydia\tWives\t0\n#rank\tGuild\t0\nSerana\tGuild\t1\n"); // Lydia keeps Wives
   CHECK(merged.outfits == 1 && merged.people == 1 && merged.ranks == 1);
   CHECK(Encode(merged.state));
   // A second import adds nothing.
   const auto again = MergeLegacy(merged.state, legacy);
   CHECK(again.state.wardrobe == merged.state.wardrobe && again.state.ranks == merged.state.ranks && again.outfits == 0 && again.people == 0 && again.ranks == 0);
   // An empty save takes the older choices whole (ids may move up from 1).
   const auto fresh = MergeLegacy(State{}, legacy);
   const auto f = nlohmann::json::parse(fresh.state.wardrobe);
   CHECK(f["outfits"].size() == 2 && f["assignments"]["Serana"] == f["outfits"][1]["id"] && fresh.people == 2);
   // Broken older choices change nothing.
   const auto broken = MergeLegacy(save, State{"not json", ""});
   CHECK(broken.state.wardrobe == nlohmann::json::parse(save.wardrobe).dump() && broken.state.ranks == save.ranks && broken.outfits == 0);
 }
 // Choices that can't be encoded write the last good record again instead of dropping it.
 {
   std::string lastGood;
   const auto first = RecordToWrite(a, lastGood);
   CHECK(first && first->fresh && lastGood == *bytes && first->bytes == *bytes);
   for (const State& broken : {State{"not json", ""}, State{"[]", ""}, State{"{}", std::string(MaxBytes, 'x')}, State{"{}", std::string("a\0b", 3)}}) {
     const auto again = RecordToWrite(broken, lastGood);
     CHECK(again && !again->fresh && again->bytes == *bytes && lastGood == *bytes);
     State back; CHECK(Decode(again->bytes, 1, back) && back.ranks == a.ranks);
   }
   // A good save after a bad one writes the new choices and becomes the last good.
   const auto later = RecordToWrite(newGame, lastGood);
   CHECK(later && later->fresh && lastGood == *empty);
   // Nothing good yet (a new game whose first choices are broken): nothing is written.
   std::string none;
   CHECK(!RecordToWrite(State{"not json", ""}, none) && none.empty());
 }
 // Invalid UTF-8 bytes in choices encode safely without throwing nlohmann::json::type_error.
 {
   const State badUtf8{R"({"outfits":[],"assignments":{}})", "NPC\t\xFF\xFE\t0\n"};
   const auto encoded = Encode(badUtf8);
   CHECK(encoded.has_value());
   State decoded;
   CHECK(Decode(*encoded, 1, decoded));
 }
 std::cout<<"PASS character choices: save isolation, restoration, invalid/truncated/future/oversized records, legacy merge, last good record kept\n";
}
