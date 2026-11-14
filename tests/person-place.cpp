// DHUB-121: where a person's Location picture is centred (src/PersonPlace.h), every case.
#include <cstdlib>
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

#include "PersonPlace.h"

using namespace DovahHub::PersonPlace;

int main()
{
    // Outdoors wins; inside, the door out; then the location's marker; else nowhere.
    for (int bits = 0; bits < 8; ++bits) {
        const Facts facts{ (bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0 };
        const From expect = facts.exterior ? From::Here : facts.door ? From::Door : facts.marker ? From::Marker : From::Unknown;
        CHECK(Choose(facts) == expect);
    }
    CHECK(Choose(Facts{}) == From::Unknown);
    CHECK(Name(From::Here) == "here" && Name(From::Door) == "door" && Name(From::Marker) == "marker" && Name(From::Unknown) == "unknown");
    // On the map's picture or not: edges count, outside doesn't, and a broken picture never does.
    CHECK(OnMap(0, 0, -100, 100, 50, -50) && OnMap(-100, 50, -100, 100, 50, -50) && OnMap(100, -50, -100, 100, 50, -50));
    CHECK(!OnMap(101, 0, -100, 100, 50, -50) && !OnMap(0, -51, -100, 100, 50, -50));
    CHECK(!OnMap(0, 0, 100, -100, 50, -50) && !OnMap(0, 0, -100, 100, -50, 50));
    std::cout << "PASS person place: outdoors where they are, inside the door out, else their location's marker, else no picture" << std::endl;
    return 0;
}
