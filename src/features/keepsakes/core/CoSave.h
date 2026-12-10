#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The co-save's byte format (DKS-5): little-endian numbers and length-prefixed strings, each feature in a record of its
// own with its own version. A reader of version N reads every version up to N; a record from a newer DLL is skipped
// whole (logged), so an older Keepsakes never misreads it. Pure; the plugin hands the bytes to SKSE.
namespace keepsakes::cosave
{
    class Writer
    {
    public:
        void U8(std::uint8_t a_v) { _bytes.push_back(a_v); }
        void U32(std::uint32_t a_v)
        {
            for (int i = 0; i < 4; ++i) _bytes.push_back(static_cast<std::uint8_t>(a_v >> (8 * i)));
        }
        void F32(float a_v);
        void F64(double a_v);
        void Str(std::string_view a_v);  // at most 64 KiB: longer is cut on a whole character

        const std::vector<std::uint8_t>& Bytes() const { return _bytes; }

    private:
        std::vector<std::uint8_t> _bytes;
    };

    class Reader
    {
    public:
        explicit Reader(const std::vector<std::uint8_t>& a_bytes) :
            _bytes(a_bytes)
        {}

        // each returns false (and leaves the reader failed) when the bytes run out
        bool U8(std::uint8_t& a_v);
        bool U32(std::uint32_t& a_v);
        bool F32(float& a_v);
        bool F64(double& a_v);
        bool Str(std::string& a_v);

        bool Failed() const { return _failed; }
        bool AtEnd() const { return _at >= _bytes.size(); }

    private:
        const std::vector<std::uint8_t>& _bytes;
        std::size_t                      _at = 0;
        bool                             _failed = false;
    };

    // ---- placed objects: every reference Keepsakes put in the world --------------------------------------------------

    enum class Kind : std::uint8_t
    {
        Plaque = 1,      // the board under a trophy
        Trophy = 2,      // the trophy itself (a Hearthfire static, a skull, a mask, a club)
        Mount = 3,       // a mask or club mount
        Poster = 4,
        PosterTorn = 5,
        Mailbox = 6,     // DKS-24: beside an inn's door
        KeptPoster = 7,  // DKS-57: a poster the player tore down, hung in their home (owner: its keepsake book)
        Portrait = 8,    // DKS-62: a portrait in its frame (owner: the portrait's id)
        Charter = 9,     // DKS-63: a charter in its frame (owner: the charter's id)
        WritingBox = 10, // DKS-64: a writing box on a table (owner: its id)
    };

    struct Placed
    {
        std::uint32_t id = 0;     // ours, never reused within a save
        Kind          kind = Kind::Plaque;
        std::uint32_t ref = 0;    // the reference's form ID (FF... for one the game created)
        std::uint32_t owner = 0;  // the trophy or poster it belongs to (that feature's id)
        std::string   cell;       // the cell's FormKey, "Skyrim.esm|0x165A7"
        float         x = 0, y = 0, z = 0, heading = 0;
    };

    struct PlacedTable
    {
        static constexpr std::uint32_t kVersion = 1;

        std::uint32_t       nextId = 1;
        std::vector<Placed> items;

        std::uint32_t                Add(Placed a_item);  // gives it the next id, returns the id
        const Placed*                Find(std::uint32_t a_id) const;
        const Placed*                FindRef(std::uint32_t a_ref) const;
        std::vector<const Placed*>   OwnedBy(std::uint32_t a_owner) const;
        bool                         Remove(std::uint32_t a_id);

        std::vector<std::uint8_t>    Write() const;
        // nullopt for a newer version than kVersion or broken bytes
        static std::optional<PlacedTable> Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version);
    };

    // DKS-39: a reference the game made while playing (PlaceAtMe): everything Keepsakes places, and the placing preview.
    // Its form ID is FF......, never a plugin's.
    constexpr bool IsMadeRef(std::uint32_t a_ref) { return (a_ref >> 24) == 0xFF; }

    // DKS-39: the placing preview a save kept. A quicksave while placing (no menu opens, so placing isn't cancelled)
    // writes the preview into the save, and nothing tracks it after a load. Its reference is kept in a record of its own
    // (one form ID, 0 for none).
    struct PreviewRecord
    {
        static constexpr std::uint32_t kVersion = 1;

        static std::vector<std::uint8_t> Write(std::uint32_t a_ref);
        // nullopt for a newer version than kVersion or broken bytes
        static std::optional<std::uint32_t> Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version);
    };

    // after a load, the preview a save kept is removed when it is still a made reference of a preview's form, nothing is
    // being placed, and it isn't one of the placed objects (never a hung mailbox, plaque or mount)
    bool IsStrayPreview(const PlacedTable& a_placed, std::uint32_t a_ref, bool a_previewForm, bool a_placing);
}
