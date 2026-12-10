#include <set>
#include <string>

#include "Harness.h"
#include "core/Json.h"
#include "core/heraldry/Arms.h"
#include "core/heraldry/Blazon.h"
#include "core/heraldry/Earned.h"
#include "core/heraldry/Generator.h"
#include "core/heraldry/Render.h"
#include "core/heraldry/ShareCode.h"

using namespace dovah;
using namespace dovah::heraldry;

namespace
{
    Arms Plain()
    {
        Arms a;
        a.tinctures = { Tincture::Azure, Tincture::Argent };
        a.groups.push_back({ Charge::Wolf, Tincture::Argent });
        return a;
    }
}

TEST("thanes: each hold has a canton of its own, a metal and a colour in a partition no other hold uses (DHR-20)")
{
    std::set<Division> partitions;
    for (int h = 0; h < static_cast<int>(Hold::kCount); ++h) {
        const auto hold = static_cast<Hold>(h);
        const auto c = CantonOf(hold);
        CHECK(c.division != Division::Plain && !Clash(c.tinctures[0], c.tinctures[1]) && !IsFur(c.tinctures[0]) && !IsFur(c.tinctures[1]));
        partitions.insert(c.division);
        CHECK(FromName<Hold>(Name(hold)) == hold && !HoldName(hold).empty() && !HoldLabel(hold).empty());
    }
    CHECK(partitions.size() == static_cast<std::size_t>(Hold::kCount));
    CHECK(HoldName(Hold::Reach) == "the Reach" && HoldLabel(Hold::Reach) == "The Reach" && Name(Hold::Whiterun) == "whiterun");
}

TEST("thanes: a Thane's canton goes through JSON, share codes and the blazon, and back (DHR-20)")
{
    for (int h = 0; h < static_cast<int>(Hold::kCount); ++h) {
        Arms a = Plain();
        a.thane = static_cast<Hold>(h);
        Normalise(a);
        // JSON
        const auto json = ToJson(a).Dump();
        CHECK(json.find(R"("thane":")" + std::string(Name(*a.thane)) + "\"") != std::string::npos);
        CHECK(FromJson(json) == a);
        // share code: format 10, only when there is one
        const auto code = Encode(a);
        CHECK(Decode(code) == a);
        // the blazon names the hold and draws its design back
        const auto text = Blazon(a);
        CHECK(text.find(" for " + std::string(HoldName(*a.thane))) != std::string::npos);
        const auto read = ParseBlazon(text, a.shape);
        CHECK(read.arms && *read.arms == a);
    }
    Arms w = Plain();
    w.thane = Hold::Whiterun;
    CHECK(Blazon(w) == "Azure, a wolf's head erased argent, a canton per bend Or and vert for Whiterun");
    // without one, the arms keep the code and JSON they had
    const Arms plain = Plain();
    CHECK(ToJson(plain).Dump().find("thane") == std::string::npos && Decode(Encode(plain)) == plain);
    CHECK(Encode(plain) != Encode(w));
    // a canton in another hold's design, or a hold that isn't one, isn't read
    CHECK(!ParseBlazon("Azure, a canton per bend vert and Or for Whiterun", Shape::Heater).arms);
    CHECK(!ParseBlazon("Azure, a canton per bend Or and vert for Riverwood", Shape::Heater).arms);
    CHECK(!FromJson(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["azure"]},"thane":"riverwood"})"));
    // a plain canton still reads as one
    const auto canton = ParseBlazon("Azure, a canton Or", Shape::Heater);
    CHECK(canton.arms && canton.arms->Find(OrdinaryType::Canton) && !canton.arms->thane);
}

TEST("thanes: a Thane's canton and a canton can't be borne together; a roll keeps it only with the ordinaries (DHR-20)")
{
    Arms a = Plain();
    a.thane = Hold::Pale;
    CHECK(Structure(a).empty());
    a.ordinaries.push_back({ OrdinaryType::Canton, Tincture::Or });
    CHECK(Structure(a) == std::vector<std::string>{ "two-cantons" });
    CHECK(!FromJson(ToJson(a)));
    a.ordinaries.clear();
    Random r("thane");
    Locks  keep;
    keep.ordinaries = true;
    CHECK(Roll(r, a, keep).thane == Hold::Pale);
    CHECK(!Roll(r, a, {}).thane);
}

TEST("thanes: the canton is drawn in its two tinctures where a canton lies, on shields, cloth and banners (DHR-20)")
{
    Arms a = Plain();
    const auto before = RenderSvg(a, { "t", 0, Finish::Flat });
    a.thane = Hold::Rift;
    const auto svg = RenderSvg(a, { "t", 0, Finish::Flat });
    CHECK(svg != before && svg.find("clip-path=\"url(#tt)\"") != std::string::npos);
    CHECK(svg.find(Hex(Tincture::Purpure, Finish::Flat)) != std::string::npos && svg.find(Hex(Tincture::Or, Finish::Flat)) != std::string::npos);
    RenderOptions cloth{ "c", 0, Finish::Flat };
    cloth.cloth = true;
    CHECK(RenderSvg(a, cloth).find(Hex(Tincture::Purpure, Finish::Flat)) != std::string::npos);
    // every hold's canton draws, chequy included
    for (int h = 0; h < static_cast<int>(Hold::kCount); ++h) {
        a.thane = static_cast<Hold>(h);
        const auto c = CantonOf(*a.thane);
        const auto drawn = RenderSvg(a, { "t", 0, Finish::Flat });
        CHECK(drawn.find(Hex(c.tinctures[0], Finish::Flat)) != std::string::npos && drawn.find(Hex(c.tinctures[1], Finish::Flat)) != std::string::npos);
    }
    // a banner made from the arms carries it in its tinctures
    a.thane = Hold::Whiterun;
    const auto banner = BannerFromArms(a);
    CHECK(banner.layers.size() > BannerFromArms(Plain()).layers.size());
}

TEST("thanes: one grant per hold, after the dragon and Sovngarde, each opening its hold's canton (DHR-20)")
{
    CHECK(static_cast<int>(Grant::ThaneHaafingar) == 2 && static_cast<int>(Grant::ThaneWinterhold) == 1 + static_cast<int>(Hold::kCount));
    CHECK(static_cast<int>(Grant::ArchMage) == 2 + static_cast<int>(Hold::kCount) && static_cast<int>(Grant::kCount) == 17);  // the guilds' offices after
    for (int h = 0; h < static_cast<int>(Hold::kCount); ++h) {
        const auto hold = static_cast<Hold>(h);
        const auto g = ThaneOf(hold);
        CHECK(HoldOf(g) == hold && GrantFor(hold) == g && Name(g) == "thane-" + std::string(Name(hold)));
    }
    CHECK(!HoldOf(Grant::Dragon) && !HoldOf(Grant::Sovngarde));
    Arms a = Plain();
    a.thane = Hold::Falkreath;
    Earned e;
    CHECK(Missing(a, e) == std::vector<Grant>{ Grant::ThaneFalkreath });
    e.Add(Grant::ThaneFalkreath);
    CHECK(Missing(a, e).empty());
    Earned back;
    CHECK(back.Read(e.Write(), Earned::kFormatVersion) && back == e);
    // the game's record: one per hold, an Empire and a Stormcloak variable each, as FavorJarlsMakeFriendsScript has them
    const auto records = ThaneRecords();
    CHECK(records.size() == static_cast<std::size_t>(Hold::kCount));
    for (std::size_t i = 0; i < records.size(); ++i) {
        CHECK(records[i].hold == static_cast<Hold>(i));
        CHECK(records[i].imperial.starts_with("::") && records[i].imperial.ends_with("_var") && records[i].imperial.find("Imp") != std::string_view::npos);
        CHECK(records[i].sons.starts_with("::") && records[i].sons.ends_with("_var") && records[i].sons.find("Sons") != std::string_view::npos);
    }
    CHECK(records[static_cast<int>(Hold::Rift)].imperial == "::RiftImpGetoutofJail_var");  // the game's own spelling
    CHECK(kThaneQuest == 0x87E24 && kThaneScript == "FavorJarlsMakeFriendsScript");
}

TEST("guild offices: four new charges, each opened by heading a guild, never rolled, written and read back (DHR-20)")
{
    const std::pair<Charge, Grant> offices[] = { { Charge::Eye, Grant::ArchMage }, { Charge::BattleAxe, Grant::Harbinger }, { Charge::Lozenge, Grant::GuildMaster },
                                                 { Charge::Hand, Grant::Listener } };
    for (const auto& [charge, grant] : offices) {
        CHECK(GrantFor(charge) == grant && IsOffice(grant) && !HoldOf(grant));
        Arms a = Plain();
        a.groups[0].charge = charge;
        a.groups[0].tincture = Tincture::Or;
        Normalise(a);
        CHECK(FromJson(ToJson(a)) == a && Decode(Encode(a)) == a);
        const auto read = ParseBlazon(Blazon(a), a.shape);
        CHECK(read.arms && *read.arms == a);
        CHECK(Missing(a, {}) == std::vector<Grant>{ grant });
        // as a crest too
        Arms c = Plain();
        c.achievement.crest = charge;
        CHECK(Missing(c, {}) == std::vector<Grant>{ grant });
        // drawn: something new on the field
        CHECK(RenderSvg(a, { "o", 0, Finish::Flat }) != RenderSvg(Plain(), { "o", 0, Finish::Flat }));
    }
    CHECK(Name(Grant::ArchMage) == "arch-mage" && Name(Grant::GuildMaster) == "guild-master" && Name(Grant::Listener) == "listener");
    CHECK(Name(Charge::Eye) == "eye" && Name(Charge::Hand) == "hand" && FromName<Charge>("battleAxe") == Charge::BattleAxe);
    // the names before 0.4.28 read as the office's new charge
    CHECK(FromName<Charge>("book") == Charge::Eye && FromName<Charge>("horn") == Charge::BattleAxe && FromName<Charge>("purse") == Charge::Lozenge &&
          FromName<Charge>("dagger") == Charge::Hand);
    Arms eye = Plain();
    eye.groups[0].charge = Charge::Eye;
    eye.groups[0].tincture = Tincture::Or;
    CHECK(Blazon(eye) == "Azure, an eye irradiated Or");
    // each reads back from its blazon, one or three of them
    for (const Charge c : { Charge::Eye, Charge::BattleAxe, Charge::Lozenge, Charge::Hand })
        for (const auto arrangement : { Arrangement::Single, Arrangement::ThreeTwoAndOne }) {
            Arms a = Plain();
            a.groups[0].charge = c;
            a.groups[0].arrangement = arrangement;
            a.groups[0].count = CountOf(arrangement);
            const auto back = ParseBlazon(Blazon(a), a.shape);
            CHECK(back.arms && *back.arms == a);
        }
    // rolls never draw them
    Random r("offices");
    for (int i = 0; i < 400; ++i)
        for (const auto& g : Roll(r, Plain(), {}).groups) CHECK(g.charge < Charge::Eye);
    // the game's record: two factions, two quests, one each
    const auto records = OfficeRecords();
    CHECK(records.size() == 4);
    for (std::size_t i = 0; i < records.size(); ++i) {
        CHECK(records[i].grant == offices[i].second);
        CHECK((records[i].faction != 0) != (records[i].quest != 0));
    }
    CHECK(records[0].faction == 0x103372 && records[1].faction == 0x1070DD && records[2].quest == 0xD7D69 && records[3].quest == 0x1EA53);
}

TEST("sibling deeds: a foal opens the horse in every posture but rearing, a Reclamator the cogwheel (DHR-20)")
{
    CHECK(Name(Grant::Foal) == "foal" && Name(Grant::Reclamator) == "reclamator" && !IsOffice(Grant::Foal) && !HoldOf(Grant::Reclamator));
    // the horse rearing is open; walking, standing, sitting and lying wait for a foal
    Arms a = Plain();
    a.groups[0].charge = Charge::HorseRampant;
    a.groups[0].tincture = Tincture::Argent;
    CHECK(Missing(a, {}).empty());
    for (const auto posture : { Posture::Passant, Posture::Statant, Posture::Sejant, Posture::Couchant }) {
        a.groups[0].posture = posture;
        CHECK(Missing(a, {}) == std::vector<Grant>{ Grant::Foal });
        Earned foal;
        foal.Add(Grant::Foal);
        CHECK(Missing(a, foal).empty());
    }
    // the other beasts' postures are open
    a.groups[0].charge = Charge::WolfRampant;
    a.groups[0].posture = Posture::Passant;
    CHECK(Missing(a, {}).empty());
    // the cogwheel: a new charge, drawn, named, coded, and waiting for a Reclamator
    Arms c = Plain();
    c.groups[0].charge = Charge::Cogwheel;
    c.groups[0].tincture = Tincture::Or;
    Normalise(c);
    CHECK(GrantFor(Charge::Cogwheel) == Grant::Reclamator && Missing(c, {}) == std::vector<Grant>{ Grant::Reclamator });
    CHECK(Blazon(c) == "Azure, a cogwheel Or" && Decode(Encode(c)) == c && FromJson(ToJson(c)) == c);
    const auto read = ParseBlazon(Blazon(c), c.shape);
    CHECK(read.arms && *read.arms == c);
    CHECK(RenderSvg(c, { "g", 0, Finish::Flat }) != RenderSvg(Plain(), { "g", 0, Finish::Flat }));
    Random r("cogs");
    for (int i = 0; i < 300; ++i)
        for (const auto& g : Roll(r, Plain(), {}).groups) CHECK(g.charge != Charge::Cogwheel);
}

TEST("augmentations: the dragon's canton of honour, written, read, drawn, and kept to the canton's place (DHR-20)")
{
    Arms a = Plain();
    a.augmentation = Augmentation::Dragon;
    Normalise(a);
    CHECK(Structure(a).empty() && Name(Augmentation::Dragon) == "dragon");
    CHECK(FromJson(ToJson(a)) == a && Decode(Encode(a)) == a);
    CHECK(Blazon(a) == "Azure, a wolf's head erased argent, a canton gules charged with a dragon displayed Or");
    const auto read = ParseBlazon(Blazon(a), a.shape);
    CHECK(read.arms && *read.arms == a);
    // with a Thane's canton too in a share code's format, each comes back
    Arms both = a;
    both.augmentation.reset();
    both.thane = Hold::Pale;
    CHECK(Decode(Encode(both)) == both);
    // one canton at a time
    both.augmentation = Augmentation::Dragon;
    CHECK(Structure(both) == std::vector<std::string>{ "two-cantons" });
    // drawn: gules, with the dragon in Or
    const auto svg = RenderSvg(a, { "d", 0, Finish::Flat });
    CHECK(svg.find("dcdragonf") != std::string::npos && svg.find(Hex(Tincture::Gules, Finish::Flat)) != std::string::npos);
    // a canton of any kind lies over the field's charges: they are kept out of its corner (the chief's are not)
    CHECK(svg.find("<g clip-path=\"url(#dk)\">") != std::string::npos);
    Arms canton = Plain();
    canton.ordinaries.push_back({ OrdinaryType::Canton, Tincture::Or });
    CHECK(RenderSvg(canton, { "p", 0, Finish::Flat }).find("url(#pk)") != std::string::npos);
    CHECK(RenderSvg(Plain(), { "p", 0, Finish::Flat }).find("url(#pk)") == std::string::npos);
    // waits for the dragon soul like the dragon itself
    CHECK(Missing(a, {}) == std::vector<Grant>{ Grant::Dragon });
    // offered: the dragon's and each hold's canton; WithCanton puts it in the canton's place
    CHECK(OffersCanton(Grant::Dragon) && OffersCanton(Grant::ThaneRift) && !OffersCanton(Grant::Sovngarde) && !OffersCanton(Grant::ArchMage));
    Arms plain = Plain();
    plain.ordinaries.push_back({ OrdinaryType::Canton, Tincture::Or });
    const auto put = WithCanton(plain, Grant::Dragon);
    CHECK(put.augmentation == Augmentation::Dragon && !put.Find(OrdinaryType::Canton) && Structure(put).empty());
    CHECK(WithCanton(put, Grant::ThaneRift).thane == Hold::Rift && !WithCanton(put, Grant::ThaneRift).augmentation);
    Earned e;
    e.Add(Grant::Dragon);
    CHECK(NextOffer(e, Plain()) == Grant::Dragon && !NextOffer(e, put));
    e.Answer(Grant::Dragon);
    CHECK(!NextOffer(e, Plain()));
    Random r("aug");
    CHECK(!Roll(r, a, {}).augmentation);
}

TEST("augmentations: the dragon's canton may bear the dragon's head instead, as a choice; the whole dragon stays the offer (DHR-20)")
{
    Arms a = Plain();
    a.augmentation = Augmentation::DragonHead;
    Normalise(a);
    CHECK(Structure(a).empty() && Name(Augmentation::DragonHead) == "dragonHead" && FromName<Augmentation>("dragonHead") == Augmentation::DragonHead);
    CHECK(FromJson(ToJson(a)) == a && Decode(Encode(a)) == a);
    CHECK(Blazon(a) == "Azure, a wolf's head erased argent, a canton gules charged with a dragon's head erased Or");
    const auto read = ParseBlazon(Blazon(a), a.shape);
    CHECK(read.arms && *read.arms == a);
    // drawn: its own drawing, not the whole dragon's
    const auto svg = RenderSvg(a, { "h", 0, Finish::Flat });
    CHECK(svg.find("hcdragonheadf") != std::string::npos && svg.find("hcdragonf") == std::string::npos);
    // it waits for the dragon soul too, and once borne the dragon's canton isn't offered again
    CHECK(Missing(a, {}) == std::vector<Grant>{ Grant::Dragon });
    Earned e;
    e.Add(Grant::Dragon);
    CHECK(!NextOffer(e, a));
    // the offer, accepted, is the whole dragon
    CHECK(WithCanton(Plain(), Grant::Dragon).augmentation == Augmentation::Dragon);
}
