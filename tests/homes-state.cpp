#include "HomesState.h"
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <iostream>

using DovahHub::Homes::Storage::Decode;
using DovahHub::Homes::Storage::Encode;
using DovahHub::Homes::Storage::HiddenHome;
using DovahHub::Homes::Storage::State;
using DovahHub::Homes::Storage::Visit;
using Json = nlohmann::json;

namespace
{
    constexpr const char* kHome = "Skyrim.esm|00012345";
    constexpr const char* kCustom = "MyHome.esp|00080001";

    State Example()
    {
        State state;
        state.visits[kHome] = { 12.5, "13th Last Seed" };
        state.hidden[kCustom] = { "Custom Home", "The Rift" };
        return state;
    }

    void RejectWithoutChanging(const std::string& text, std::uint32_t version, State& state)
    {
        const auto stable = [&]() {
            std::string encoded;
            assert(Encode(state, 2, encoded));
            return encoded;
        }();
        assert(!Decode(text, version, state));
        std::string after;
        assert(Encode(state, 2, after) && after == stable);
    }
}

int main()
{
    State state = Example();
    std::string encoded;
    assert(Encode(state, 2, encoded));

    State v2;
    assert(Decode(encoded, 2, v2) && v2.visits.size() == 1 && v2.hidden.size() == 1);
    assert(v2.hidden.at(kCustom).name == "Custom Home");
    std::cout << "PASS valid v2 record and hidden-home persistence\n";

    State v1;
    assert(Decode(R"({"v":1,"visits":{"Skyrim.esm|00012345":[4.0,"4th Hearthfire"]}})", 1, v1));
    assert(v1.visits.size() == 1 && v1.hidden.empty());
    assert(Decode(R"({"v":2,"visits":{}})", 2, v1) && v1.visits.empty() && v1.hidden.empty());
    std::cout << "PASS valid v1 record, empty home list and missing optional v2 hidden field\n";

    State unchanged = Example();
    RejectWithoutChanging("{broken", 2, unchanged);
    RejectWithoutChanging(R"({"v":2,"hidden":{}})", 2, unchanged);
    RejectWithoutChanging(R"({"v":2,"visits":{"Skyrim.esm|00012345":["12","date"]}})", 2, unchanged);
    RejectWithoutChanging(R"({"v":2,"visits":{"Skyrim.esm|00012345":[12,"date"]},"hidden":{"MyHome.esp|00080001":{"name":7}}})", 2, unchanged);
    std::cout << "PASS corrupt JSON, missing required fields and invalid field types are atomic\n";

    std::string longName(257, 'x');
    Json oversizedName = { { "v", 2u }, { "visits", Json::object() }, { "hidden", Json::object() } };
    oversizedName["hidden"][kCustom] = { { "name", longName } };
    RejectWithoutChanging(oversizedName.dump(), 2, unchanged);
    std::string longKey(161, 'x');
    Json oversizedKey = { { "v", 2u }, { "visits", Json::object() } };
    oversizedKey["visits"][longKey] = { 12.0, "date" };
    RejectWithoutChanging(oversizedKey.dump(), 2, unchanged);
    std::cout << "PASS oversized names and identity keys are rejected without truncation\n";

    State tooMany;
    for (std::size_t i = 0; i < 65; ++i) {
        char key[64]{};
        std::snprintf(key, sizeof(key), "Mod.esp|%08X", static_cast<unsigned>(i + 1));
        tooMany.visits[key] = Visit{ static_cast<double>(i), "day" };
    }
    assert(!Encode(tooMany, 2, encoded));
    State tooManyHidden;
    for (std::size_t i = 0; i < 129; ++i) {
        char key[64]{};
        std::snprintf(key, sizeof(key), "Mod.esp|%08X", static_cast<unsigned>(i + 1));
        tooManyHidden.hidden[key] = HiddenHome{ "Home", "Hold" };
    }
    assert(!Encode(tooManyHidden, 2, encoded));
    std::cout << "PASS visit and hidden-home limits prevent oversized state\n";

    RejectWithoutChanging(R"({"v":2,"visits":{"Skyrim.esm|00012345":[1,"a"],"Skyrim.esm|00012345":[2,"b"]}})", 2, unchanged);
    assert(Decode(R"({"v":2,"visits":{"Skyrim.esm|00012345":[2,"saved"]},"hidden":{"MyHome.esp|00080001":{"name":"Custom Home","hold":"The Rift"}}})", 2, unchanged));
    unchanged.hidden.erase(kCustom); // restore hidden home: the exclusion is removed, not the visit.
    assert(unchanged.visits.contains(kHome) && !unchanged.hidden.contains(kCustom));
    unchanged.hidden[kCustom] = { "Custom Home", "The Rift" }; // rediscovery must not invent a new record.
    assert(unchanged.hidden.size() == 1 && unchanged.visits.size() == 1);
    std::cout << "PASS duplicate keys, restore, save changes and rediscovery exclusion semantics\n";

    State custom;
    custom.hidden[kCustom] = { "A custom player's home", "Haafingar" };
    assert(Encode(custom, 2, encoded) && Decode(encoded, 2, custom) && custom.hidden.at(kCustom).name == "A custom player's home");
    std::cout << "PASS custom-home identity and names remain distinct from relationship roles\n";
    State owned;
    owned.confirmed[kCustom] = {"My home", "The Rift"};
    assert(Encode(owned, 3, encoded));
    State reloaded;
    assert(Decode(encoded, 3, reloaded));
    assert(reloaded.confirmed.at(kCustom).name == "My home");
    assert(!Encode(owned, 2, encoded));
    assert(Decode(R"({"v":2,"visits":{}})", 2, reloaded) && reloaded.confirmed.empty());
    assert(Decode(R"({"v":1,"visits":{}})", 1, reloaded) && reloaded.confirmed.empty());
    assert(!Decode(R"({"v":3,"visits":{},"confirmed":{"bad":{}}})", 3, reloaded));
    assert(!Decode(R"({"v":4,"visits":{}})", 4, reloaded));
    std::cout << "PASS confirmed homes persist per save; older records never promote visits to ownership\n";
    using DovahHub::Homes::Storage::ConfirmedOwnership;
    assert(ConfirmedOwnership(true, true, false, false)); // bought Breezehome
    assert(!ConfirmedOwnership(true, false, false, false)); // unbought vanilla home
    assert(!ConfirmedOwnership(false, true, false, false)); // mod assigns owner before purchase
    assert(!ConfirmedOwnership(false, false, false, false)); // visits and beds give no proof
    assert(ConfirmedOwnership(false, false, true, false)); // bought Hearthfire plot
    assert(ConfirmedOwnership(false, false, false, true)); // player-confirmed mod home
    // Base game, DLC and Creation Club cells are official: a room the player owns there is acquired.
    using DovahHub::Homes::Storage::IsOfficialPlugin;
    for (const char* official : { "Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", "Dragonborn.esm",
                                  "ccEEJSSE005-cave.esm", "ccEEJSSE004-hall.esl", "ccbgssse031-advcyrus.esm", "CCQDRSSE001-SURVIVALMODE.ESL" }) {
        assert(IsOfficialPlugin(official));
    }
    assert(ConfirmedOwnership(IsOfficialPlugin("Dragonborn.esm"), true, false, false)); // bought Severin Manor
    assert(ConfirmedOwnership(IsOfficialPlugin("ccEEJSSE005-cave.esm"), true, false, false)); // bought Bloodchill Manor
    // Mods stay out, including names that only start like a Creation Club file.
    for (const char* mod : { "Elysium Estate.esp", "ccGallowsHall.esp", "cc_house.esm", "ccabcsse01.esp", "ccabSSE001-x.esl", "Skyrim.esm.bak", "" }) {
        assert(!IsOfficialPlugin(mod));
    }
    assert(!ConfirmedOwnership(IsOfficialPlugin("Elysium Estate.esp"), true, false, false)); // mod home owned by default
    std::cout << "PASS actual ownership policy: no default mod ownership, visits or beds promoted\n";
    // DHUB-59: a home's key or its own finished quest shows it was acquired, in a mod home too; default
    // ownership still doesn't. The reason is what the log says.
    using DovahHub::Homes::Storage::Evidence;
    using DovahHub::Homes::Storage::KeyFor;
    using DovahHub::Homes::Storage::OwnershipReason;
    Evidence breezehome; breezehome.official = true; breezehome.holdsKey = true;  // bought; its room not loaded yet
    assert(OwnershipReason(breezehome) == "you hold its key");
    breezehome.playerOwnsRoom = true;
    assert(OwnershipReason(breezehome) == "its rooms are yours");
    Evidence myrwatch; myrwatch.playerOwnsRoom = true;  // a mod home the player owns from the start
    assert(OwnershipReason(myrwatch).empty());
    myrwatch.questDone = true;
    assert(OwnershipReason(myrwatch) == "its quest is done");
    myrwatch.questDone = false; myrwatch.holdsKey = true;
    assert(OwnershipReason(myrwatch) == "you hold its key");
    Evidence unbought; unbought.official = true;
    assert(OwnershipReason(unbought).empty());
    assert(KeyFor("Breezehome Key", "Breezehome") && KeyFor("key to myrwatch", "Myrwatch") && KeyFor("Proudspire Manor Key", "Proudspire Manor"));
    assert(!KeyFor("Honeyside Key", "Breezehome") && !KeyFor("Inn Key", "Inn") && !KeyFor("Breezehome Key", ""));
    std::cout << "PASS acquisition evidence: keys and a home's own quest count, default mod ownership still doesn't\n";
}
