// DHR-21: whole beasts in every posture, built from shared limbs.
#include <string>

#include "Harness.h"
#include "core/Json.h"
#include "core/heraldry/Arms.h"
#include "core/heraldry/Blazon.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/ShareCode.h"

using namespace dovah;
using namespace dovah::heraldry;

namespace
{
    constexpr Charge kBeasts[] = { Charge::WolfRampant, Charge::BearRampant, Charge::HorseRampant, Charge::SabreCatRampant, Charge::MammothRampant, Charge::Elk, Charge::Goat };
    constexpr Posture kPostures[] = { Posture::Rampant, Posture::Passant, Posture::Statant, Posture::Sejant, Posture::Couchant };

    Arms Beast(Charge a_charge, Posture a_posture, int a_count = 1)
    {
        Arms a;
        a.tinctures = { Tincture::Azure };
        ChargeGroup g{ a_charge, Tincture::Argent, false, a_count, a_count == 1 ? Arrangement::Single : Arrangement::ThreeTwoAndOne, Place::Field };
        g.posture = a_posture;
        a.groups = { g };
        Normalise(a);
        return a;
    }
}

TEST("postures: the whole beasts stand in each, but for the bear passant and mammoth statant charges")
{
    for (const auto c : kBeasts)
        for (const auto p : kPostures) {
            const bool expected = !(c == Charge::BearRampant && p == Posture::Passant) && !(c == Charge::MammothRampant && p == Posture::Statant);
            CHECK(HasPosture(c, p) == expected);
        }
    CHECK(HasPosture(Charge::Tower, Posture::Rampant) && !HasPosture(Charge::Tower, Posture::Sejant) && !HasPosture(Charge::Wolf, Posture::Passant));
    // what can't stand so is put back to rampant
    CHECK(Beast(Charge::BearRampant, Posture::Passant).groups[0].posture == Posture::Rampant);
    CHECK(Beast(Charge::Tower, Posture::Couchant).groups[0].posture == Posture::Rampant);
    CHECK(Beast(Charge::WolfRampant, Posture::Couchant).groups[0].posture == Posture::Couchant);
}

TEST("postures: every one keeps through JSON, the share code and the blazon")
{
    for (const auto c : kBeasts)
        for (const auto p : kPostures) {
            if (!HasPosture(c, p)) continue;
            for (const int count : { 1, 3 }) {
                const auto a = Beast(c, p, count);
                const auto json = FromJson(*json::Parse(ToJson(a).Dump()));
                CHECK(json && *json == a);
                const auto code = Decode(Encode(a));
                CHECK(code && *code == a);
                const auto blazon = Blazon(a);
                const auto back = ParseBlazon(blazon, a.shape);
                CHECK(back.arms && *back.arms == a);
            }
        }
    CHECK(Blazon(Beast(Charge::WolfRampant, Posture::Sejant)) == "Azure, a wolf sejant argent");
    CHECK(Blazon(Beast(Charge::SabreCatRampant, Posture::Couchant, 3)).find("three sabre cats couchant argent") != std::string::npos);
    // a rampant beast keeps the code it had: no posture byte
    const auto rampant = Encode(Beast(Charge::WolfRampant, Posture::Rampant));
    CHECK(rampant != Encode(Beast(Charge::WolfRampant, Posture::Passant)));
    CHECK(Decode(rampant)->groups[0].posture == Posture::Rampant);
    // a posture JSON can't read is refused, not guessed
    CHECK(!FromJson(*json::Parse(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"charges":[{"id":"wolfRampant","tincture":"argent","count":1,"posture":"flying"}]})")));
}

TEST("postures: each draws its own beast, its hidden outlines masked, crowned and holding included")
{
    const RenderOptions options{ "t-", 0, Finish::Flat, false };
    for (const auto c : kBeasts) {
        const auto rampant = RenderSvg(Beast(c, Posture::Rampant), options);
        CHECK((rampant.find("<mask") == std::string::npos) == (c < Charge::Elk));  // the elk and goat are posed limbs even rearing
        for (const auto p : kPostures) {
            if (p == Posture::Rampant || !HasPosture(c, p)) continue;
            auto a = Beast(c, p);
            const auto svg = RenderSvg(a, options);
            CHECK(svg != rampant && svg.find("<mask") != std::string::npos && svg.find("nan") == std::string::npos);
            if (CanBeArmed(c)) {
                a.groups[0].armed = Tincture::Gules;
                a.groups[0].crowned = Tincture::Or;
                a.groups[0].holding = Charge::Sword;
                Normalise(a);
                const auto dressed = RenderSvg(a, options);
                CHECK(dressed != svg && dressed.find("nan") == std::string::npos);
            }
        }
    }
}
