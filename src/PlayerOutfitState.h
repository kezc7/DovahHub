#pragma once

#ifdef max
#    undef max
#endif

#include "Utf8Cut.h"
#include "third_party/nlohmann/json.hpp"
#include <array>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace DovahHub::PlayerOutfits
{
    constexpr std::size_t kMaxPresets=64, kMaxPieces=64, kMaxInventory=8192;
    struct Piece
    {
        std::uint32_t form=0, enchantment=0, uniqueOwner=0, slots=0;
        std::uint16_t unique=0;
        float health=1;
        std::string name;
        bool unresolved=false;
        // Runtime-only facts; never stored as equipped state.
        bool worn=false, protectedPiece=false, blocked=false;
        int count=1;
    };
    struct Preset { std::uint32_t id=0; std::string name; std::vector<Piece> pieces; };
    // Situational outfits. slots: 0 Everyday, 1 Town, 2 Home, 3 Bed; each a preset id or 0
    // (Everyday: what you had on; others: same as Everyday). remembered is what was worn
    // before the first situational change, restored on the way out.
    struct Auto { bool enabled=false; std::array<std::uint32_t,4> slots{}; std::vector<Piece> remembered; bool wearing=false; };
    struct State { std::uint32_t nextId=1; std::vector<Preset> presets; Auto automatic; };
    struct Plan { std::vector<std::size_t> remove, equip; std::string error; };
    enum class AutomaticStatus : std::uint8_t { Idle, Pending, Applying, Verifying, Succeeded, Failed, Cancelled };
    struct AutomaticProgress
    {
        AutomaticStatus status=AutomaticStatus::Idle;
        int desiredSituation=-1;
        std::uint64_t desiredSettings=0;
        int appliedSituation=-1;
        std::uint64_t appliedSettings=std::numeric_limits<std::uint64_t>::max();
        std::uint32_t attempts=0;
        void Request(int situation,std::uint64_t settings);
        void BeginAttempt();
        void Verify();
        void Succeed();
        void Fail();
        void Cancel();
        void Disable();
        void ResetAttempts();
        bool Needs(int situation,std::uint64_t settings) const;
        bool CanRetry(std::uint32_t limit) const;
    };
    nlohmann::json PieceJson(const Piece& piece);
    bool Matches(const Piece& wanted,const Piece& carried);
    int FindPiece(const Piece& wanted,const std::vector<Piece>& carried); // -2 = ambiguous unique ID
    // keepProtected: leave worn quest/protected pieces on instead of refusing (automatic changes).
    Plan MakePlan(const std::vector<Piece>& wanted,const std::vector<Piece>& carried,bool keepProtected=false);
    // Preset id for a situation, or 0. For Everyday, 0 means what you had on.
    std::uint32_t AutoPreset(const State& state,int situation);
    std::string PutPreset(State& state,Preset preset);
    std::string Encode(const State& state);
    bool Decode(std::string_view text,State& state);
}
