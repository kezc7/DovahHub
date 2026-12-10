#include "Place.h"

#include "Localization.h"

namespace dovah::core
{
    namespace
    {
        // a game name with nothing in it but spaces is no name
        [[nodiscard]] bool Named(std::string_view name) noexcept
        {
            return name.find_first_not_of(" \t") != std::string_view::npos;
        }
    }

    std::string PlaceName(const PlaceFacts& facts, const PlaceWords& words)
    {
        if (Named(facts.location)) return facts.location;
        if (Named(facts.cell)) return facts.cell;
        // the worldspace stands in for a hold only outside Tamriel: "Skyrim" is everywhere in it
        const std::string_view region = Named(facts.hold) ? std::string_view(facts.hold) :
                                        !facts.tamriel && Named(facts.world) ? std::string_view(facts.world) :
                                                                               std::string_view();
        if (Named(facts.marker)) {
            return region.empty() ? Fill(words.nearOnly, { facts.marker }) : Fill(words.nearBoth, { facts.marker, region });
        }
        if (Named(facts.hold)) return Fill(words.wilds, { facts.hold });
        if (!region.empty()) return std::string(region);
        return {};
    }
}
