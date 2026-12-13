#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Bounty.h"
#include "core/CoSave.h"

// Where posters go and what each place shows (DKS-8). Pure; the plugin places, dresses and removes.
namespace keepsakes::spots
{
    // A place for a poster: shipped in PosterSpots.json (from the game's own doors, "approx": the DLL finds the wall
    // beside the door) or marked in game by a tester (/keepsakes.poster.mark, exact: the wall's point and the way it faces).
    struct Spot
    {
        std::string hold;
        std::string kind;     // "inn", "gate", "marked"
        std::string world;    // the worldspace's FormKey ("" for an interior)
        std::string cell;     // an interior's FormKey (marked in an interior); "" outside
        std::string door;     // the door a starter spot is beside (its FormKey), the anchor for placing; "" for marked
        float       x = 0, y = 0, z = 0;
        float       heading = 0;  // degrees: the door's heading (approx) or the wall's normal (exact)
        bool        approx = true;

        // stable across loads and file edits that don't move it: the hold and the rounded position
        std::string   Id() const;
        std::uint32_t Number() const;  // Id hashed, the placed objects' owner
    };

    // the spots of a file ({"version":1,"spots":[...]}); a broken file gives none and a_error says why
    std::vector<Spot> Parse(std::string_view a_json, std::string* a_error = nullptr);

    // the marked file's text with one more spot (a_existing may be "" for a new file)
    std::string AppendMarked(std::string_view a_existing, const Spot& a_spot);

    // DKS-61: an inn found from its door in game (a city mod's, when the hold had no inn spot), for
    // PosterSpots-found.json: kept as it is, a door spot (approx) of kind "inn"
    std::string AppendFound(std::string_view a_existing, const Spot& a_spot);
    // whether a hold already has an inn spot, shipped, marked or found
    bool HasInnSpot(const std::vector<Spot>& a_spots, std::string_view a_hold);

    // ---- what a place shows ----------------------------------------------------------------------------------------

    enum class Show : std::uint8_t
    {
        Nothing = 0,
        Poster = 1,
        Torn = 2,
    };

    struct State
    {
        std::uint32_t spot = 0;        // Spot::Number
        Show          shown = Show::Nothing;
        std::uint32_t placed = 0;      // the placed object's id (cosave::PlacedTable), 0 for none
        double        tornSince = -1;  // game days when the bounty cleared and the poster was torn; -1: not torn
        double        emptyUntil = 0;  // the player tore it down: nothing here until then
        bool          refined = false; // an approx spot settled on its wall
        bool          unusable = false;// no wall was found beside the door (tried again next load)
        float         x = 0, y = 0, z = 0, heading = 0;  // where it hangs (radians), once refined
    };

    inline constexpr double kTornDays = 1.0;     // a torn poster hangs a game day, then goes
    inline constexpr double kTornDownDays = 3.0; // after the player tears one down, guards put a new one up in three days

    // what the place should show now
    Show Want(bool a_postersOn, bounty::Tier a_tier, bool a_hasArt, const State& a_state, double a_now);

    class Table
    {
    public:
        static constexpr std::uint32_t kVersion = 1;

        State&                    Get(std::uint32_t a_spot);  // made when missing
        const State*              Find(std::uint32_t a_spot) const;
        const std::vector<State>& All() const { return _states; }
        std::vector<State>&       All() { return _states; }
        void                      Clear() { _states.clear(); }

        std::vector<std::uint8_t> Write() const;
        bool                      Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version);

    private:
        std::vector<State> _states;
    };

    // ---- posters the player tore down: the keepsake books -----------------------------------------------------------

    struct Keepsake
    {
        std::uint32_t book = 0;   // index into the plugin's poster keepsake books (0..31)
        std::string   hold;
        bounty::Tier  tier = bounty::Tier::Wanted;
        std::int32_t  reward = 0;
        double        postedDays = 0;  // when the tier was reached
        double        takenDays = 0;   // when the player tore it down
        std::string   picture;         // the PNG the tab shows, in SKSE\Plugins\DovahHub\pictures\keepsakes (DHUB-239)
        // DKS-57: hung in a home (record version 2): the placed object's id (cosave::PlacedTable), 0 when not hung
        std::uint32_t placed = 0;
        std::string   home;
    };

    class Keepsakes
    {
    public:
        static constexpr std::uint32_t kVersion = 2;  // 2: where a kept poster hangs (DKS-57)

        // the book to give for a new keepsake: a free one, else the oldest a_inUse doesn't hold
        std::optional<std::uint32_t> FreeBook(std::uint32_t a_books, const std::vector<std::uint32_t>& a_inUse) const;
        Keepsake&                    Put(Keepsake a_keepsake);  // replaces whatever that book was
        const Keepsake*              ForBook(std::uint32_t a_book) const;
        Keepsake*                    ForBook(std::uint32_t a_book);
        // DKS-57: the books whose posters hang at home, never given again while they hang
        std::vector<std::uint32_t>   Hung() const;
        const std::vector<Keepsake>& All() const { return _items; }
        void                         Clear() { _items.clear(); }

        std::vector<std::uint8_t> Write() const;
        bool                      Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version);

    private:
        std::vector<Keepsake> _items;
    };
}
