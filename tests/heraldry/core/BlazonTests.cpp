#include <string>

#include "Harness.h"
#include "core/heraldry/Blazon.h"
#include "core/heraldry/Generator.h"
#include "core/heraldry/ShareCode.h"

using namespace dovah::heraldry;

namespace
{
    Arms Make(Division a_division, Tincture a_t0, Tincture a_t1, std::vector<Ordinary> a_ordinaries, std::vector<ChargeGroup> a_groups)
    {
        Arms a;
        a.division = a_division;
        a.tinctures = { a_t0, a_t1 };
        a.ordinaries = std::move(a_ordinaries);
        a.groups = std::move(a_groups);
        Normalise(a);
        return a;
    }
}

TEST("blazon: the page reference's cases read the same")
{
    // the expected strings of tests/page/generator.test.cjs, for the arms both models can hold
    CHECK(Blazon(Make(Division::Plain, Tincture::Azure, Tincture::Argent, { { OrdinaryType::Bordure, Tincture::Argent } },
              { { Charge::Dragon, Tincture::Or, false, 1, Arrangement::Single, Place::Field } })) == "Azure, a dragon displayed Or, a bordure argent");
    CHECK(Blazon(Make(Division::PerBendSinister, Tincture::Sable, Tincture::Or, {}, { { Charge::Wolf, Tincture::Argent, true, 1, Arrangement::Single, Place::Field } })) ==
          "Per bend sinister sable and Or, a wolf's head erased counterchanged");
    CHECK(Blazon(Make(Division::Plain, Tincture::Gules, Tincture::Argent, { { OrdinaryType::Chevron, Tincture::Or } },
              { { Charge::Tower, Tincture::Argent, false, 3, Arrangement::Single, Place::Field } })) == "Gules, a chevron Or between three towers argent");
    CHECK(Blazon(Make(Division::Plain, Tincture::Or, Tincture::Azure, { { OrdinaryType::Cross, Tincture::Sable } }, {})) == "Or, a cross sable");
    CHECK(Blazon(Make(Division::Plain, Tincture::Vert, Tincture::Argent, { { OrdinaryType::Chief, Tincture::Argent } },
              { { Charge::Axe, Tincture::Or, false, 1, Arrangement::Single, Place::Field } })) == "Vert, an axe Or, a chief argent");
    CHECK(Blazon(Make(Division::Paly, Tincture::Argent, Tincture::Azure, {}, {})) == "Paly of six argent and azure");
}

TEST("blazon: chiefs with charges, a bordure named before the chief that surmounts it (DHR-44), arrangements named")
{
    CHECK(Blazon(Make(Division::Plain, Tincture::Azure, Tincture::Argent,
              { { OrdinaryType::Chevron, Tincture::Or }, { OrdinaryType::Chief, Tincture::Argent }, { OrdinaryType::Bordure, Tincture::Gules } },
              { { Charge::Wolf, Tincture::Argent, false, 3, Arrangement::Single, Place::Field }, { Charge::Crown, Tincture::Gules, false, 3, Arrangement::InFess, Place::OnChief } })) ==
          "Azure, a chevron Or between three wolves' heads erased argent, a bordure gules, on a chief argent three crowns gules");
    CHECK(Blazon(Make(Division::Plain, Tincture::Sable, Tincture::Argent, {}, { { Charge::Tower, Tincture::Or, false, 3, Arrangement::InPale, Place::Field } })) ==
          "Sable, three towers in pale Or");
    CHECK(Blazon(Make(Division::Plain, Tincture::Sable, Tincture::Argent, {}, { { Charge::Sword, Tincture::Argent, false, 2, Arrangement::Two, Place::Field } })) ==
          "Sable, two swords erect argent");
    CHECK(Blazon(Make(Division::Plain, Tincture::Gules, Tincture::Argent, { { OrdinaryType::Chief, Tincture::Or } },
              { { Charge::Sun, Tincture::Gules, false, 1, Arrangement::Single, Place::OnChief } })) == "Gules, on a chief Or a sun in splendour gules");
}

TEST("blazon: every rolled shield gets a sentence with each part named")
{
    Random r("blazon");
    for (int i = 0; i < 2000; ++i) {
        const auto a = Roll(r, Arms{}, Locks{});
        const auto text = Blazon(a);
        CHECK(!text.empty() && text[0] >= 'A' && text[0] <= 'Z');
        CHECK(text.find("{") == std::string::npos);
        for (const auto& o : a.ordinaries) CHECK(text.find(std::string(Name(o.type)) == "chief" ? "chief" : std::string(Name(o.type))) != std::string::npos);
    }
}

TEST("charges: the beasts rampant sit beside the heads and the walking bear, named, coded and rolled")
{
    // DHR-15: added after the first sixteen, so arms already saved and share codes already given keep their charges
    CHECK(static_cast<int>(Charge::WolfRampant) == 16 && static_cast<int>(Charge::Elk) == 21 && static_cast<int>(Charge::Eye) == 23 && static_cast<int>(Charge::kCount) == 28);  // DHR-50: the elk and goat after; DHR-20: the guilds' four
    const std::pair<Charge, const char*> rampant[] = { { Charge::WolfRampant, "a wolf rampant" }, { Charge::BearRampant, "a bear rampant" },
        { Charge::HorseRampant, "a horse rampant" }, { Charge::SabreCatRampant, "a sabre cat rampant" }, { Charge::MammothRampant, "a mammoth rampant" } };
    for (const auto& [charge, words] : rampant) {
        const auto a = Make(Division::Plain, Tincture::Gules, Tincture::Or, {}, { { charge, Tincture::Or, false, 1, Arrangement::Single, Place::Field } });
        CHECK(Blazon(a) == std::string("Gules, ") + words + " Or");
        const auto back = Decode(Encode(a));
        CHECK(back && back->Group(Place::Field) && back->Group(Place::Field)->charge == charge);
    }
    CHECK(Blazon(Make(Division::Plain, Tincture::Azure, Tincture::Or, {}, { { Charge::WolfRampant, Tincture::Argent, false, 3, Arrangement::ThreeTwoAndOne, Place::Field } })) ==
          "Azure, three wolves rampant argent");
    // the heads and the walking bear are still what they were
    CHECK(Blazon(Make(Division::Plain, Tincture::Gules, Tincture::Or, {}, { { Charge::Bear, Tincture::Or, false, 1, Arrangement::Single, Place::Field } })) == "Gules, a bear passant Or");
    // a free roll can land on any of them
    Random r("rampant");
    int    found = 0;
    for (int i = 0; i < 4000 && found != 0x1f; ++i) {
        const auto a = Roll(r, Arms{}, Locks{});
        for (const auto place : { Place::Field, Place::OnChief })
            if (const auto* g = a.Group(place); g && g->charge >= Charge::WolfRampant) found |= 1 << (static_cast<int>(g->charge) - static_cast<int>(Charge::WolfRampant));
    }
    CHECK(found == 0x1f);
}
