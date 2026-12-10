#include "Harness.h"

#include <set>
#include <string>

#include "core/LetterText.h"
#include "core/Localization.h"
#include "core/Notice.h"

using namespace keepsakes;
using namespace keepsakes::notice;

TEST("notice: one remark at a time, and one per person per thing a game day")
{
    Cooldowns c;
    const auto troll = TrophyKey(3, 0xFF000801);
    CHECK(c.Ready(troll, 10.0, 100.0));
    c.Made(troll, 10.0, 100.0);
    CHECK(!c.Ready(PosterKey("Whiterun"), 10.0, 120.0));  // too soon after the last, whatever it's about
    CHECK(c.Ready(PosterKey("Whiterun"), 10.0, 146.0));   // 45 seconds on
    CHECK(!c.Ready(troll, 10.5, 200.0));                  // the same person and trophy, the same day
    CHECK(c.Ready(troll, 11.0, 200.0));                   // a day on
    CHECK(c.Ready(TrophyKey(3, 0xFF000802), 10.2, 200.0));  // someone else
    c.Clear();
    CHECK(c.Ready(troll, 10.0, 0.0));
}

TEST("notice: the keys name what was remarked on")
{
    CHECK(TrophyKey(7, 0x13BAB) == "trophy:7:00013BAB");
    CHECK(PosterKey("Rift") == "poster:Rift");
}

TEST("notice: trophy lines vary, the arms line only for a plaque that bears them")
{
    std::set<std::string_view> lines;
    for (std::uint32_t seed = 0; seed < 12; ++seed) {
        CHECK(TrophyLine(seed, false) != "Your arms, on the wall. Very grand.");
        lines.insert(TrophyLine(seed, true));
    }
    CHECK(lines.size() == 3);
    CHECK(TrophyLine(0, true) == "Your arms, on the wall. Very grand.");
    CHECK(Format(kSaid, "en", { "Ysolda", Format(TrophyLine(1, false), "en", { "Frost Troll" }) }) == "Ysolda: \"Frost Troll... it still looks ready to bite.\"");
    CHECK(Format(kSaid, "en", { "Guard", std::string(kPosterLine) }) == "Guard: \"Hold on... I've seen your face on a poster.\"");
}
