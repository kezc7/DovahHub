#include "CharacterChoices.h"
#undef NDEBUG
#include <cassert>
#include <iostream>
using namespace DovahHub::CharacterChoices;
int main() {
 State a{R"({"outfits":[{"id":1,"name":"A","items":[]}],"assignments":{"Skyrim.esm|000A2C94":1}})", "NPC\tFriend\t0\n"};
 const auto bytes = Encode(a); assert(bytes);
 State loaded; assert(Decode(*bytes,1,loaded)); assert(loaded.ranks==a.ranks);
 State newGame; assert(newGame.wardrobe=="{}" && newGame.ranks.empty());
 const auto empty = Encode(newGame); assert(empty);
 assert(Decode(*empty,1,loaded)); assert(loaded.wardrobe=="{}" && loaded.ranks.empty());
 assert(Decode(*bytes,1,loaded)); const auto previous=loaded.wardrobe;
 for (auto malformed : {"{}", "{", R"({"wardrobe":[],"ranks":""})", R"({"wardrobe":{},"ranks":3})", R"({"wardrobe":{"outfits":{}},"ranks":""})"}) {
   assert(!Decode(malformed,1,loaded)); assert(loaded.wardrobe==previous);
 }
 assert(!Decode(*bytes,2,loaded)); assert(!Decode(bytes->substr(0,bytes->size()-1),1,loaded));
 assert(!Encode({"{}",std::string(MaxBytes,'x')}));
 std::cout<<"PASS character choices: save isolation, restoration, invalid/truncated/future/oversized records\n";
}
