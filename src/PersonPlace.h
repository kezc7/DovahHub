#pragma once
// DHUB-121: where a person's Location picture is centred, with no game types. Outdoors, where they are; inside, the
// door out of that interior; failing that, their location's own map marker; else nowhere, and the page shows no
// picture at all rather than one that isn't of their place. PeopleNearby.inc reads the game and asks this.
#include <string_view>

namespace DovahHub::PersonPlace
{
    enum class From { Here, Door, Marker, Unknown };

    struct Facts
    {
        bool exterior = false;  // in an exterior cell of a worldspace, with a position
        bool door = false;      // inside, and a door of that interior leads to an exterior
        bool marker = false;    // their location (or a parent of it) has a map marker in a worldspace
    };

    inline From Choose(const Facts& a_facts)
    {
        if (a_facts.exterior) return From::Here;
        if (a_facts.door) return From::Door;
        if (a_facts.marker) return From::Marker;
        return From::Unknown;
    }

    inline std::string_view Name(From a_from)
    {
        return a_from == From::Here ? "here" : a_from == From::Door ? "door" : a_from == From::Marker ? "marker" : "unknown";
    }

    // Is a world position inside a map picture's edges (world units; top is the larger y)? Outside, there's nothing of
    // that map to show around them.
    inline bool OnMap(float a_x, float a_y, float a_left, float a_right, float a_top, float a_bottom)
    {
        return a_right > a_left && a_top > a_bottom && a_x >= a_left && a_x <= a_right && a_y >= a_bottom && a_y <= a_top;
    }
}
