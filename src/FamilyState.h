#pragma once

#include "third_party/nlohmann/json.hpp"
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace DovahHub::Family
{
    constexpr std::size_t kMaxMembers = 512;
    struct Member
    {
        std::uint32_t id = 0;
        std::uint32_t actor = 0;
        std::uint32_t otherParent = 0;
        std::string name;
        std::string role = "child";
        std::string parentage = "unspecified";
        std::string stage = "unspecified";
        // Separate from parentage: a biological child can also be adopted into the household.
        bool adopted = false;
        bool hidden = false;
        bool edited = false;
        std::string source = "Manual";
        std::string sourceKey;
    };
    struct State
    {
        std::uint32_t nextId = 1;
        std::vector<Member> members;
    };
    nlohmann::json ToJson(const Member& member);
    bool FromJson(const nlohmann::json& data, Member& member);
    std::string Validate(const Member& member);
    bool ReadReloadedStage(int value, Member& member);
    std::string Put(State& state, Member member);
    std::string Merge(State& state, Member member, std::uint32_t otherId);
    void Import(State& state, const Member& discovered);
    std::string Encode(const State& state);
    bool Decode(std::string_view text, State& state);

    // DHUB-79: the family as DovahHub_API.h's GetFamilyJson gives it to modules. a_actor(formId) gives the actor's key
    // ("Skyrim.esm|0x13BAB", "" when there's no such actor) and whether they're dead. Removed members are left out;
    // children with a recorded birth order (Fertility Mode Reloaded's registry) come first, eldest first.
    struct ApiActor
    {
        std::string key;
        bool dead = false;
    };
    nlohmann::json ApiJson(const State& state, const std::function<ApiActor(std::uint32_t)>& a_actor);
    // What a module reading GetFamilyJson would see change (who, their role, stage and parentage), for
    // kMsgFamilyChanged. A death or a name the game shows differently isn't a change of family.
    std::string ApiSignature(const State& state);
}
