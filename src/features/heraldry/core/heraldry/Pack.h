#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// DHR-51: charge packs. Other mods and players drop SVG files into Data/SKSE/Plugins/DovahHeraldry/Charges/<pack>/, and
// each becomes a charge in the Herald tab. This reads the subset chosen in DovahSuite PO's DHR-CHARGE-PACKS.md (B):
// <path>, <rect>, <circle>, <ellipse>, <line>, <polyline> and <polygon>, in <svg> and <g>, each with its transform
// applied; fill and stroke as attributes or in a style attribute. Anything else (text, images, <use>, <style>,
// gradients, links, scripts) is skipped and named, never followed. A part's colour says what it is: white the body,
// black the dark details, red the claws and teeth, blue the tongue, an unfilled stroke a drawn line (class="body" and
// so on says it too). Every part is turned into absolute moves, lines and cubic curves and fitted into the 100 x 100
// box the built-in charges use, so a pack can draw at any size and DovahHeraldry draws its outline.
namespace dovah::heraldry
{
    enum class PackPartKind : std::uint8_t { Body, Dark, Line, Armed, Langued };

    struct PackPart
    {
        PackPartKind kind = PackPartKind::Body;
        std::string  d;  // in the 100 x 100 box
        bool         operator==(const PackPart&) const = default;
    };

    struct PackLimits
    {
        static constexpr std::size_t kMaxBytes = 64 * 1024;    // a file
        static constexpr std::size_t kMaxShapes = 64;          // drawn parts in a file
        static constexpr std::size_t kMaxCommands = 4000;      // path commands in a file, once shapes are paths
        static constexpr std::size_t kMaxCharges = 200;        // files read from a pack
        static constexpr std::size_t kMaxPacks = 20;           // packs read
        static constexpr std::size_t kMaxName = 24;            // a pack's or charge's id, from its folder or file name
    };

    struct SvgRead
    {
        std::vector<PackPart>    parts;    // empty with why set when the file can't be a charge
        std::string              why;      // why not, for the log
        std::vector<std::string> skipped;  // elements left out, each once, for the log
    };

    // One SVG file's text as a charge's parts
    SvgRead ReadChargeSvg(std::string_view a_text);

    // A pack's or charge's id from its folder or file name: lower-case letters and digits, other runs a "-", at most
    // kMaxName; "" when nothing is left ("Griffin Rampant.svg" -> "griffin-rampant")
    std::string PackSlug(std::string_view a_name);

    struct PackCharge
    {
        std::string                        pack, name;  // slugs: the charge's id is "pack/name"
        std::string                        english;     // its name in the blazon ("griffin rampant")
        std::map<std::string, std::string> labels;      // the Herald tab's name in each language (pack.json); "en" at least
        std::vector<PackPart>              parts;
        bool                               armed = false, langued = false;  // it has claws and teeth, a tongue
        std::string Id() const { return pack + "/" + name; }
        std::string Label(std::string_view a_language) const;
    };

    // The packs read at load, shared by the renderer, the requests and the API. Filled once on a worker, then read
    // from any thread.
    class PackRegistry
    {
    public:
        static PackRegistry& Global();

        void Add(PackCharge a_charge);  // replaces one with the same id
        void Clear();
        std::shared_ptr<const PackCharge>              Find(std::string_view a_id) const;  // "pack/name"
        std::vector<std::shared_ptr<const PackCharge>> All() const;                         // by pack, then name

    private:
        mutable std::mutex                                                     _lock;
        std::map<std::string, std::shared_ptr<const PackCharge>, std::less<>> _charges;
    };

    // pack.json's names: {"names":{"griffin":{"en":"Griffin","de":"Greif"}}} sets each charge's labels by its slug, and
    // an "en" one its blazon words. Unknown or bad entries are left out.
    void ApplyPackNames(std::vector<PackCharge>& a_charges, std::string_view a_json);
}
