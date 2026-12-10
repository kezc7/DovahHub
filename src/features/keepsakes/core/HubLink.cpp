#include "core/HubLink.h"

#include <format>

namespace keepsakes::hublink
{
    bool Available(const Link& a_link) { return a_link.found && a_link.registered; }

    std::string AbsentLog(const Link& a_link)
    {
        if (Available(a_link)) return {};
        const auto why = !a_link.found ? std::string("DovahHub not found")
                                       : std::format("DovahHub {}.{}.{} refused the Keepsakes module", a_link.version / 10000, a_link.version / 100 % 100,
                                             a_link.version % 100);
        return why +
               ": Keepsakes is a DovahHub add-on. Still working: wanted posters (hung and taken down), letters that come by courier "
               "(read as notes), trophies earned, and everything placed before. Needs DovahHub: the Keepsakes tab and its settings "
               "(DovahHubKeepsakes.ini still applies), writing and tearing up letters, letters from friends and kin, mounting and "
               "taking down trophies, and reading a poster keepsake.";
    }

    bool Once::Take()
    {
        if (_taken) return false;
        _taken = true;
        return true;
    }
}
