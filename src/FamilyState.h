#pragma once

#include "third_party/nlohmann/json.hpp"
#include <cstdint>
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
}
