// DHUB-68: keys go to other mods as "Skyrim.esm|0x13BAB" (the form DovahHub_API.h has always documented),
// from DovahHub's own FormKey "Skyrim.esm|00013BAB"; anything that isn't a FormKey is left as it is.
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "ApiKey.h"
#include "HomesState.h"
#include <iostream>

using DovahHub::ApiKey;

int main()
{
    CHECK(ApiKey("Skyrim.esm|00013BAB") == "Skyrim.esm|0x13BAB");
    CHECK(ApiKey("LU_Sally.esp|00000001") == "LU_Sally.esp|0x1");
    CHECK(ApiKey("Update.esm|000A2C94") == "Update.esm|0xA2C94");
    CHECK(ApiKey("A|B.esp|00000801") == "A|B.esp|0x801");  // the last bar splits
    CHECK(ApiKey("player") == "player" && ApiKey("") == "" && ApiKey("Skyrim.esm|") == "Skyrim.esm|" && ApiKey("Skyrim.esm|0x13BAB") == "Skyrim.esm|0x13BAB");
    CHECK(ApiKey("Skyrim.esm|nothex") == "Skyrim.esm|nothex");
    std::cout << "PASS api-key: FormKeys go out as Plugin|0xID, anything else unchanged\n";

    using DovahHub::Homes::Storage::Evidence;
    using DovahHub::Homes::Storage::OwnershipCode;
    using DovahHub::Homes::Storage::OwnershipReason;
    Evidence plot; plot.boughtPlot = true;
    Evidence rooms; rooms.official = true; rooms.playerOwnsRoom = true;
    Evidence key; key.holdsKey = true;
    Evidence quest; quest.questDone = true;
    Evidence confirmed; confirmed.confirmed = true;
    Evidence none; none.playerOwnsRoom = true;  // a mod home owned by default
    CHECK(OwnershipCode(plot) == "plot" && OwnershipCode(rooms) == "rooms" && OwnershipCode(key) == "key" && OwnershipCode(quest) == "quest" &&
           OwnershipCode(confirmed) == "confirmed" && OwnershipCode(none).empty());
    for (const auto& e : { plot, rooms, key, quest, confirmed, none }) CHECK(OwnershipCode(e).empty() == OwnershipReason(e).empty());
    std::cout << "PASS api-key: a home's reason code follows the same rules as the log's reason\n";
}
