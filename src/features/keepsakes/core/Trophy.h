#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Trophies (DKS-9 to DKS-11), as pure rules and records: which kill is a trophy, how each family is shown in a home,
// and what is kept. The plugin reads the game and DovahDamage, places, and tells the story.
namespace keepsakes::trophy
{
    // the trophy family of a race, by the race's editor ID ("TrollFrostRace" -> "frostTroll"); "" for none
    std::string_view FamilyOfRace(std::string_view a_raceEditorId);

    // DKS-44: how a family is shown, upright and level, never lying on the floor.
    //   Plaque     a skull (the dragon's, the mammoth's) hangs on the wall centred on our plaque, sized to it, facing out
    //   Plinth     a Hearthfire figure (a whole animal) stands on the game's own trophy pedestal at the foot of the wall,
    //              centred under the plaque
    //   MaskMount  a dragon priest mask rests on our padded mount, its back on the pads and its chin on the chin rest
    //   ClubMount  a giant's club lies level along the wall in our two iron cradles
    enum class Hang : std::uint8_t
    {
        Plaque,
        Plinth,
        MaskMount,
        ClubMount,
    };

    // A box in an object's own axes (+Y is where it faces, +Z up), as its mesh is in the game
    struct Box
    {
        float x1 = 0, y1 = 0, z1 = 0, x2 = 0, y2 = 0, z2 = 0;
    };

    struct Display
    {
        Hang  hang = Hang::Plinth;
        Box   box;             // the piece's bounds, measured from its mesh in the game's own files
        float yaw = 0;         // radians added to the wall's heading so that it faces out, from the mesh's own axes
        bool  large = false;   // Plinth: Hearthfire's large pedestal (else the small one)
        float along = 0;       // ClubMount: the point of its length (its own +Y) centred over the cradles
    };
    Display DisplayFor(std::string_view a_family);

    // A point in the wall's frame: across the wall (a piece's own +X when it faces out, so the left of someone looking at
    // it), out from the wall, and up from the floor
    struct WallPoint
    {
        float across = 0, out = 0, up = 0;
    };

    // What the plugin places for a trophy, in the wall's frame, the wall at out = 0 where the player aimed
    struct Layout
    {
        Hang      hang = Hang::Plinth;
        WallPoint plaque;            // the plaque's origin (the middle of its back, on the wall)
        float     plaqueScale = 1;   // the plaque sized to a skull
        WallPoint piece;             // the trophy's origin
        float     yaw = 0;           // added to the wall's heading
        WallPoint stand;             // the pedestal's or the mount's origin (none for a skull)
        bool      large = false;     // which pedestal
    };
    // a_aimUp: how high above the floor the player aimed
    Layout LayoutFor(std::string_view a_family, float a_aimUp);

    // A box turned by a yaw (the game's heading: clockwise from above, +Y toward +X) and moved to a point
    Box Turned(const Box& a_box, float a_yaw);

    // DKS-54: where a standing trophy's pedestal will stand, in the wall's frame (x across, y out, z up from the floor),
    // for the placing preview; nullopt for a family that hangs on the wall
    std::optional<Box> Footprint(std::string_view a_family);

    // The measured parts the layout fits pieces to (keepsake_models.py builds ours; Hearthfire's pedestals are measured)
    namespace parts
    {
        inline constexpr float kPlaqueHalfWidth = 15.0f, kPlaqueHalfHeight = 18.7f, kPlaqueDepth = 2.9f;
        inline constexpr Box   kSmallPedestal{ -40.4f, -44.6f, -51.5f, 41.2f, 44.7f, 0.0f };  // its top at its origin
        inline constexpr Box   kLargePedestal{ -80.0f, -49.6f, -46.5f, 80.9f, 49.7f, 0.0f };
        inline constexpr float kMaskPadFront = 12.6f;      // the leather temple pads' faces, out from the wall
        inline constexpr float kMaskChinTop = -4.25f;      // the top of the leather chin rest, from the mount's middle
        inline constexpr float kCradleAcross = 26.0f;      // the two cradles, either side of the mount's middle
        inline constexpr float kCradleOut = 5.6f;          // the middle of each cradle's cup, out from the wall
        inline constexpr float kCradleSeat = -2.05f;       // the bottom of each cup, from the mount's middle
        inline constexpr float kClubUnderside = -4.1f;     // the club's shaft underside where the cradles hold it, own Z
    }

    // a kill as the plugin saw it
    struct Kill
    {
        std::string   family, name, race;
        std::uint32_t level = 0;
        bool          legendary = false;   // a Legendary creature, or a unique (named) one
        bool          biggestHit = false;  // the player's killing hit was their biggest yet (DovahDamage)
        bool          raised = false;      // DKS-47: a summon, a thrall or a reanimated corpse: never a trophy
    };

    // DKS-58: who landed the killing blow, and what the player did to the foe before it
    struct Credit
    {
        bool          byPlayer = false;    // the player's own blow
        bool          byTeammate = false;  // a follower's, or a summon's or thrall's the player commands
        double        playerDamage = -1;   // health the player's own hits took (DovahDamage); -1 when unknown
        std::uint32_t playerHits = 0;      // the player's own hits on it (counted by Keepsakes)
        double        health = 0;          // the foe's full health
    };
    inline constexpr double        kAssistShare = 0.25;  // with DovahDamage: a quarter of its health from the player
    inline constexpr std::uint32_t kAssistHits = 3;      // without: three hits of the player's own
    // whether the kill is the player's: their own blow, or a teammate's after the player did real damage. "" when it
    // counts; else why not, for the log. A raised foe is refused before this (Judge).
    std::string_view Credited(const Credit& a_credit);

    // DKS-59: the player's inscription for a plaque, cleaned: control characters and runs of spaces dropped, trimmed,
    // at most kInscription characters (whole UTF-8 characters, never half of one)
    inline constexpr std::size_t kInscription = 80;
    std::string CleanInscription(std::string_view a_text);

    struct Record
    {
        std::uint32_t id = 0;
        std::string   family, name, race;
        std::uint32_t level = 0;
        std::string   place;          // the location's name when it died
        std::string   cell;           // its cell's FormKey
        double        days = 0;       // when
        std::string   reason;         // "first", "higher", "legendary", "biggestHit"
        std::string   blow;           // the weapon or spell of the killing blow, "" when unknown
        double        damageTaken = 0;
        std::uint32_t hitsTaken = 0;
        double        fightSeconds = 0;  // from the moment it went for the player; 0 when unknown
        std::string   mask;           // a dragon priest's own mask (its FormKey), shown on the mount
        // where it hangs: the home, and the placed objects (cosave::PlacedTable ids) of the plaque, the trophy, a mount
        std::string   home, homeCell;
        std::uint32_t plaque = 0, piece = 0, mount = 0;
        // DKS-58, DKS-59 (record version 2)
        std::string   finisher;       // a teammate who landed the killing blow, "" for the player's own
        std::string   inscription;    // the player's own words for it (CleanInscription)
        bool          pinned = false;  // at the top of the Hall of Fame
        bool          hidden = false;  // left out of the Hall of Fame unless asked for
        bool          Mounted() const { return plaque != 0; }
    };

    class Table
    {
    public:
        static constexpr std::uint32_t kVersion = 2;  // 2: the finisher, the inscription, pinned and hidden

        // DKS-59: a trophy a higher kill of its family has since bettered, and that isn't on a wall or pinned
        bool Superseded(const Record& a_record) const;
        // the Hall of Fame's order: pinned first, then the newest first; hidden ones only when a_withHidden
        std::vector<const Record*> HallOfFame(bool a_withHidden) const;

        // why this kill is a trophy, or "" when it isn't; every kill of a family raises its best level
        std::string Judge(const Kill& a_kill);

        Record&                    Add(Record a_record);  // gives it the next id
        Record*                    Find(std::uint32_t a_id);
        const Record*              Find(std::uint32_t a_id) const;
        Record*                    ByPlaced(std::uint32_t a_placed);
        const std::vector<Record>& All() const { return _records; }
        std::vector<Record>&       All() { return _records; }

        // a family's best level so far (0 when none was killed)
        std::uint32_t Best(std::string_view a_family) const;
        // the Bestiary's kills from before Keepsakes: the family's best level raised, never lowered. Once per save.
        void          Seed(std::string_view a_family, std::uint32_t a_level);
        bool          Seeded() const { return _seeded; }
        void          SetSeeded() { _seeded = true; }
        void          Clear();

        std::vector<std::uint8_t> Write() const;
        bool                      Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version);

    private:
        std::vector<Record>                              _records;
        std::map<std::string, std::uint32_t, std::less<>> _best;  // family -> best level
        std::uint32_t                                    _nextId = 1;
        bool                                             _seeded = false;
    };
}
