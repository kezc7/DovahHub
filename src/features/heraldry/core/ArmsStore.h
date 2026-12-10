#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/heraldry/Arms.h"

namespace dovah
{
    // Per-save store (docs/DESIGN.md §14): every actor's arms, keyed "player" or a FormKey. The arms model is the only
    // thing stored; SVG, blazon and share code are made from it on demand. One mutex, held only to copy in or out, so
    // any thread may read.
    class ArmsStore
    {
    public:
        // co-save record version. 1 was the page prototype's (choices, svg, blazon, code); no released build wrote
        // one, and a version 1 record loads as empty.
        static constexpr std::uint32_t kFormatVersion = 2;

        std::optional<heraldry::Arms> Get(std::string_view a_actor) const;
        void                          Set(std::string_view a_actor, const heraldry::Arms& a_arms);
        bool                          Erase(std::string_view a_actor);
        void                          Clear();
        std::size_t                   Size() const;
        std::vector<std::string>      Actors() const;

        // co-save record body: count, then each actor key and its arms as model JSON. Read returns false (and leaves
        // the store empty) on a damaged or newer record; a record that is whole but holds arms that no longer validate
        // keeps the rest and skips those, counted in a_skipped.
        std::vector<std::uint8_t> Write() const;
        bool                      Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version, std::size_t* a_skipped = nullptr);

        // Provisional arms (DHR-38): first arms seeded before the player took a standing stone. They stay provisional
        // until the player changes them (any set) or takes a stone (they are seeded again then). Erase and Clear drop
        // the mark; Set leaves it, so a reseed can keep or clear it as it needs.
        static constexpr std::uint32_t kProvisionalVersion = 1;
        bool                           Provisional(std::string_view a_actor) const;
        void                           SetProvisional(std::string_view a_actor, bool a_provisional);
        // its own co-save record body (so saves from before 0.4.1, which have none, still load): count, then each key.
        // ReadProvisional returns false (and marks nothing) on a damaged or newer record.
        std::vector<std::uint8_t> WriteProvisional() const;
        bool                      ReadProvisional(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version);

        // DHR-41: a follower who bears the player's arms with a difference (none: their own arms). Its own co-save
        // record body: count, then each key and the difference's index.
        static constexpr std::uint32_t kDifferenceVersion = 1;
        heraldry::Difference           DifferenceOf(std::string_view a_actor) const;
        void                           SetDifference(std::string_view a_actor, heraldry::Difference a_difference);
        std::vector<std::string>       Differenced() const;  // the actors with one
        std::vector<std::uint8_t>      WriteDifferences() const;
        bool                           ReadDifferences(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version);

        // DHR-100: the house livery, this save's rule for followers given nothing of their own: they bear the player's
        // arms with this difference. None (the default, and a save from before) is off: they bear arms of their own. Its
        // co-save record is one byte; ReadLivery returns false (and leaves it off) on a damaged or newer record.
        static constexpr std::uint32_t kLiveryVersion = 1;
        heraldry::Difference           Livery() const;
        void                           SetLivery(heraldry::Difference a_livery);
        std::vector<std::uint8_t>      WriteLivery() const;
        bool                           ReadLivery(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version);

    private:
        mutable std::mutex                                     _lock;
        std::map<std::string, heraldry::Arms, std::less<>> _arms;
        std::vector<std::string>                           _provisional;
        std::map<std::string, heraldry::Difference, std::less<>> _differences;
        heraldry::Difference                                     _livery = heraldry::Difference::None;  // DHR-100
    };

    // GetArmsJson's reply: the arms model JSON with "blazon" and "code" added
    std::string ArmsJson(const heraldry::Arms& a_arms);

    std::string JsonEscape(std::string_view a_text);

    // The string value of a top-level key in a flat JSON object, unescaped; nullopt when missing or not a string.
    // Kept for the spike requests; new requests parse with json::Parse.
    std::optional<std::string> JsonString(std::string_view a_json, std::string_view a_key);
}
