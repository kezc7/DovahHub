#include "HomesState.h"
#include <cstdlib>
#include <cstdio>
#include <iostream>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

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
            CHECK(Encode(state, 2, encoded));
            return encoded;
        }();
        CHECK(!Decode(text, version, state));
        std::string after;
        CHECK(Encode(state, 2, after) && after == stable);
    }
}

int main()
{
    State state = Example();
    std::string encoded;
    CHECK(Encode(state, 2, encoded));

    State v2;
    CHECK(Decode(encoded, 2, v2) && v2.visits.size() == 1 && v2.hidden.size() == 1);
    CHECK(v2.hidden.at(kCustom).name == "Custom Home");

    // DHUB-282: a name that isn't valid UTF-8 (a mod's own bytes) encodes, decodes, and stays within its limit once its
    // broken bytes read as U+FFFD.
    {
        State broken = Example();
        broken.hidden[kCustom].name = std::string(DovahHub::Homes::Storage::kMaxNameLength - 1, 'a') + "\xFF";
        std::string text;
        CHECK(Encode(broken, 2, text));
        State back;
        CHECK(Decode(text, 2, back));
        CHECK(back.hidden.at(kCustom).name.size() <= DovahHub::Homes::Storage::kMaxNameLength);
        CHECK(back.hidden.at(kCustom).name.starts_with(std::string(DovahHub::Homes::Storage::kMaxNameLength - 1, 'a').substr(0, 200)));
        std::cout << "PASS a name that isn't valid UTF-8 encodes, decodes and keeps its limit\n";
    }
    std::cout << "PASS valid v2 record and hidden-home persistence\n";

    State v1;
    CHECK(Decode(R"({"v":1,"visits":{"Skyrim.esm|00012345":[4.0,"4th Hearthfire"]}})", 1, v1));
    CHECK(v1.visits.size() == 1 && v1.hidden.empty());
    CHECK(Decode(R"({"v":2,"visits":{}})", 2, v1) && v1.visits.empty() && v1.hidden.empty());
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
    CHECK(!Encode(tooMany, 2, encoded));
    State tooManyHidden;
    for (std::size_t i = 0; i < 129; ++i) {
        char key[64]{};
        std::snprintf(key, sizeof(key), "Mod.esp|%08X", static_cast<unsigned>(i + 1));
        tooManyHidden.hidden[key] = HiddenHome{ "Home", "Hold" };
    }
    CHECK(!Encode(tooManyHidden, 2, encoded));
    std::cout << "PASS visit and hidden-home limits prevent oversized state\n";

    RejectWithoutChanging(R"({"v":2,"visits":{"Skyrim.esm|00012345":[1,"a"],"Skyrim.esm|00012345":[2,"b"]}})", 2, unchanged);
    CHECK(Decode(R"({"v":2,"visits":{"Skyrim.esm|00012345":[2,"saved"]},"hidden":{"MyHome.esp|00080001":{"name":"Custom Home","hold":"The Rift"}}})", 2, unchanged));
    unchanged.hidden.erase(kCustom); // restore hidden home: the exclusion is removed, not the visit.
    CHECK(unchanged.visits.contains(kHome) && !unchanged.hidden.contains(kCustom));
    unchanged.hidden[kCustom] = { "Custom Home", "The Rift" }; // rediscovery must not invent a new record.
    CHECK(unchanged.hidden.size() == 1 && unchanged.visits.size() == 1);
    std::cout << "PASS duplicate keys, restore, save changes and rediscovery exclusion semantics\n";

    State custom;
    custom.hidden[kCustom] = { "A custom player's home", "Haafingar" };
    CHECK(Encode(custom, 2, encoded) && Decode(encoded, 2, custom) && custom.hidden.at(kCustom).name == "A custom player's home");
    std::cout << "PASS custom-home identity and names remain distinct from relationship roles\n";
    State owned;
    owned.confirmed[kCustom] = {"My home", "The Rift"};
    CHECK(Encode(owned, 3, encoded));
    State reloaded;
    CHECK(Decode(encoded, 3, reloaded));
    CHECK(reloaded.confirmed.at(kCustom).name == "My home");
    CHECK(!Encode(owned, 2, encoded));
    CHECK(Decode(R"({"v":2,"visits":{}})", 2, reloaded) && reloaded.confirmed.empty());
    CHECK(Decode(R"({"v":1,"visits":{}})", 1, reloaded) && reloaded.confirmed.empty());
    CHECK(!Decode(R"({"v":3,"visits":{},"confirmed":{"bad":{}}})", 3, reloaded));
    CHECK(!Decode(R"({"v":4,"visits":{}})", 4, reloaded));
    std::cout << "PASS confirmed homes persist per save; older records never promote visits to ownership\n";
    using DovahHub::Homes::Storage::ConfirmedOwnership;
    CHECK(ConfirmedOwnership(true, true, false, false)); // bought Breezehome
    CHECK(!ConfirmedOwnership(true, false, false, false)); // unbought vanilla home
    CHECK(!ConfirmedOwnership(false, true, false, false)); // mod assigns owner before purchase
    CHECK(!ConfirmedOwnership(false, false, false, false)); // visits and beds give no proof
    CHECK(ConfirmedOwnership(false, false, true, false)); // bought Hearthfire plot
    CHECK(ConfirmedOwnership(false, false, false, true)); // player-confirmed mod home
    // Base game, DLC and Creation Club cells are official: a room the player owns there is acquired.
    using DovahHub::Homes::Storage::IsOfficialPlugin;
    for (const char* official : { "Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", "Dragonborn.esm",
                                  "ccEEJSSE005-cave.esm", "ccEEJSSE004-hall.esl", "ccbgssse031-advcyrus.esm", "CCQDRSSE001-SURVIVALMODE.ESL" }) {
        CHECK(IsOfficialPlugin(official));
    }
    CHECK(ConfirmedOwnership(IsOfficialPlugin("Dragonborn.esm"), true, false, false)); // bought Severin Manor
    CHECK(ConfirmedOwnership(IsOfficialPlugin("ccEEJSSE005-cave.esm"), true, false, false)); // bought Bloodchill Manor
    // Mods stay out, including names that only start like a Creation Club file.
    for (const char* mod : { "Elysium Estate.esp", "ccGallowsHall.esp", "cc_house.esm", "ccabcsse01.esp", "ccabSSE001-x.esl", "Skyrim.esm.bak", "" }) {
        CHECK(!IsOfficialPlugin(mod));
    }
    CHECK(!ConfirmedOwnership(IsOfficialPlugin("Elysium Estate.esp"), true, false, false)); // mod home owned by default
    std::cout << "PASS actual ownership policy: no default mod ownership, visits or beds promoted\n";
    // DHUB-59: a home's key or its own finished quest shows it was acquired, in a mod home too; default
    // ownership still doesn't. The reason is what the log says.
    using DovahHub::Homes::Storage::Evidence;
    using DovahHub::Homes::Storage::KeyFor;
    using DovahHub::Homes::Storage::OwnershipReason;
    Evidence breezehome; breezehome.official = true; breezehome.holdsKey = true;  // bought; its room not loaded yet
    CHECK(OwnershipReason(breezehome) == "you hold its key");
    breezehome.playerOwnsRoom = true;
    CHECK(OwnershipReason(breezehome) == "its rooms are yours");
    Evidence myrwatch; myrwatch.playerOwnsRoom = true;  // a mod home the player owns from the start
    CHECK(OwnershipReason(myrwatch).empty());
    myrwatch.questDone = true;
    CHECK(OwnershipReason(myrwatch) == "its quest is done");
    myrwatch.questDone = false; myrwatch.holdsKey = true;
    CHECK(OwnershipReason(myrwatch) == "you hold its key");
    Evidence unbought; unbought.official = true;
    CHECK(OwnershipReason(unbought).empty());
    CHECK(KeyFor("Breezehome Key", "Breezehome") && KeyFor("key to myrwatch", "Myrwatch") && KeyFor("Proudspire Manor Key", "Proudspire Manor"));
    CHECK(!KeyFor("Honeyside Key", "Breezehome") && !KeyFor("Inn Key", "Inn") && !KeyFor("Breezehome Key", ""));
    std::cout << "PASS acquisition evidence: keys and a home's own quest count, default mod ownership still doesn't\n";
}
