#include "core/heraldry/Arms.h"
#include "core/heraldry/Pack.h"
#include "core/heraldry/Drawn.h"

#include <algorithm>
#include <cmath>

namespace dovah::heraldry
{
    namespace
    {
        constexpr std::string_view kShapes[] = { "heater", "kite", "round", "imperial", "banner" };
        constexpr std::string_view kDivisions[] = { "plain", "perPale", "perFess", "perBend", "perBendSinister", "quarterly", "perChevron", "gyronny", "paly", "barry", "chequy",
                                                    "perSaltire", "bendy", "bendySinister" };
        constexpr std::string_view kTinctures[] = { "or", "argent", "gules", "azure", "vert", "sable", "purpure", "ermine", "vair", "potent" };
        constexpr std::string_view kLines[] = { "straight", "wavy", "embattled", "indented", "engrailed", "invected", "dancetty", "nebuly", "raguly", "dovetailed" };
        constexpr std::string_view kOrdinaries[] = { "chief", "fess", "pale", "bend", "chevron", "cross", "saltire", "bordure", "canton", "pile", "pall", "bars", "chevronels",
                                                     "bendlets" };
        constexpr std::string_view kCharges[] = { "dragon", "wolf", "bear", "horse", "hawk", "sabreCat", "mammoth", "tree", "sword", "axe", "crown", "moon", "sun", "tower", "ship", "anvil",
                                                  "wolfRampant", "bearRampant", "horseRampant", "sabreCatRampant", "mammothRampant", "elk", "goat", "eye", "battleAxe", "lozenge",
                                                  "hand", "cogwheel" };
        // DHR-20: the guild offices' charges before 0.4.28, read as their office's charge now
        constexpr std::pair<std::string_view, Charge> kOldCharges[] = { { "book", Charge::Eye }, { "horn", Charge::BattleAxe }, { "purse", Charge::Lozenge },
                                                                        { "dagger", Charge::Hand } };
        constexpr std::string_view kPlaces[] = { "field", "onChief" };
        constexpr std::string_view kArrangements[] = { "single", "two", "threeTwoAndOne", "inPale", "inFess", "inBend", "inOrle", "seme" };
        constexpr std::string_view kCadencies[] = { "none", "label", "crescent", "mullet", "martlet", "annulet", "fleurDeLis", "rose", "crossMoline", "octofoil" };
        constexpr std::string_view kDifferences[] = { "none", "bordure", "label", "crescent", "mullet" };
        constexpr std::string_view kPostures[] = { "rampant", "passant", "statant", "sejant", "couchant" };
        constexpr std::string_view kHelms[] = { "auto", "none", "iron", "gold" };
        constexpr std::string_view kSupporters[] = { "none", "sabreCats", "wolves", "bears", "horses", "horseAndWolf" };
        constexpr std::string_view kHolds[] = { "haafingar", "reach", "whiterun", "eastmarch", "rift", "pale", "falkreath", "hjaalmarch", "winterhold" };
        constexpr std::string_view kHoldNames[] = { "Haafingar", "the Reach", "Whiterun", "Eastmarch", "the Rift", "the Pale", "Falkreath", "Hjaalmarch",
                                                    "Winterhold" };
        constexpr std::string_view kHoldLabels[] = { "Haafingar", "The Reach", "Whiterun", "Eastmarch", "The Rift", "The Pale", "Falkreath", "Hjaalmarch",
                                                     "Winterhold" };
        static_assert(std::size(kHolds) == static_cast<std::size_t>(Hold::kCount) && std::size(kHoldNames) == std::size(kHolds) &&
                      std::size(kHoldLabels) == std::size(kHolds));
        constexpr std::string_view kAugmentations[] = { "dragon", "dragonHead" };
        static_assert(std::size(kAugmentations) == static_cast<std::size_t>(Augmentation::kCount));
        static_assert(std::size(kHelms) == static_cast<std::size_t>(Helm::kCount));
        static_assert(std::size(kSupporters) == static_cast<std::size_t>(Supporters::kCount));
        static_assert(std::size(kPostures) == static_cast<std::size_t>(Posture::kCount));
        static_assert(std::size(kCadencies) == static_cast<std::size_t>(Cadency::kCount));
        static_assert(std::size(kDifferences) == static_cast<std::size_t>(Difference::kCount));

        static_assert(std::size(kShapes) == static_cast<std::size_t>(Shape::kCount));
        static_assert(std::size(kDivisions) == static_cast<std::size_t>(Division::kCount));
        static_assert(std::size(kTinctures) == static_cast<std::size_t>(Tincture::kCount));
        static_assert(std::size(kOrdinaries) == static_cast<std::size_t>(OrdinaryType::kCount));
        static_assert(std::size(kCharges) == static_cast<std::size_t>(Charge::kCount));
        static_assert(std::size(kPlaces) == static_cast<std::size_t>(Place::kCount));
        static_assert(std::size(kArrangements) == static_cast<std::size_t>(Arrangement::kCount));
        static_assert(std::size(kLines) == static_cast<std::size_t>(Line::kCount));
        static_assert(kBaseTinctures == static_cast<int>(Tincture::Ermine));

        template <class E, std::size_t N>
        std::string_view At(const std::string_view (&a_table)[N], E a_value)
        {
            const auto i = static_cast<std::size_t>(a_value);
            return i < N ? a_table[i] : std::string_view();
        }

        template <class E, std::size_t N>
        std::optional<E> Find(const std::string_view (&a_table)[N], std::string_view a_name)
        {
            for (std::size_t i = 0; i < N; ++i)
                if (a_table[i] == a_name) return static_cast<E>(i);
            return std::nullopt;
        }

        bool Fail(std::string* a_why, std::string a_text)
        {
            if (a_why) *a_why = std::move(a_text);
            return false;
        }
    }

    std::string_view Name(Shape a_v) { return At(kShapes, a_v); }
    std::string_view Name(Division a_v) { return At(kDivisions, a_v); }
    std::string_view Name(Tincture a_v) { return At(kTinctures, a_v); }
    std::string_view Name(OrdinaryType a_v) { return At(kOrdinaries, a_v); }
    std::string_view Name(Charge a_v) { return At(kCharges, a_v); }
    std::string_view Name(Place a_v) { return At(kPlaces, a_v); }
    std::string_view Name(Arrangement a_v) { return At(kArrangements, a_v); }
    std::string_view Name(Line a_v) { return At(kLines, a_v); }
    std::string_view Name(Cadency a_v) { return At(kCadencies, a_v); }
    std::string_view Name(Difference a_v) { return At(kDifferences, a_v); }
    std::string_view Name(Posture a_v) { return At(kPostures, a_v); }
    std::string_view Name(Helm a_v) { return At(kHelms, a_v); }
    std::string_view Name(Supporters a_v) { return At(kSupporters, a_v); }
    std::string_view Name(Hold a_v) { return At(kHolds, a_v); }
    std::string_view Name(Augmentation a_v) { return At(kAugmentations, a_v); }
    namespace
    {
        constexpr std::string_view kMarshals[] = { "none", "quarterlySpouse", "quarterlyCopy" };  // DHR-99
        static_assert(std::size(kMarshals) == static_cast<std::size_t>(Marshal::kCount));
    }
    std::string_view Name(Marshal a_v) { return At(kMarshals, a_v); }
    std::string_view HoldName(Hold a_v) { return At(kHoldNames, a_v); }
    std::string_view HoldLabel(Hold a_v) { return At(kHoldLabels, a_v); }

    ThaneCanton CantonOf(Hold a_hold)
    {
        using enum Tincture;
        switch (a_hold) {
        case Hold::Haafingar: return { Division::Quarterly, { Gules, Or } };
        case Hold::Reach: return { Division::PerChevron, { Gules, Argent } };
        case Hold::Whiterun: return { Division::PerBend, { Or, Vert } };
        case Hold::Eastmarch: return { Division::PerPale, { Azure, Argent } };
        case Hold::Rift: return { Division::PerFess, { Purpure, Or } };
        case Hold::Pale: return { Division::PerSaltire, { Azure, Or } };
        case Hold::Falkreath: return { Division::PerBendSinister, { Vert, Argent } };
        case Hold::Hjaalmarch: return { Division::Gyronny, { Sable, Argent } };
        default: return { Division::Chequy, { Azure, Argent } };  // Winterhold
        }
    }

    template <> std::optional<Shape> FromName<Shape>(std::string_view a_n) { return Find<Shape>(kShapes, a_n); }
    template <> std::optional<Division> FromName<Division>(std::string_view a_n) { return Find<Division>(kDivisions, a_n); }
    template <> std::optional<Tincture> FromName<Tincture>(std::string_view a_n) { return Find<Tincture>(kTinctures, a_n); }
    template <> std::optional<OrdinaryType> FromName<OrdinaryType>(std::string_view a_n) { return Find<OrdinaryType>(kOrdinaries, a_n); }
    template <> std::optional<Charge> FromName<Charge>(std::string_view a_n)
    {
        if (const auto found = Find<Charge>(kCharges, a_n)) return found;
        for (const auto& [old, charge] : kOldCharges)
            if (old == a_n) return charge;
        return std::nullopt;
    }
    template <> std::optional<Place> FromName<Place>(std::string_view a_n) { return Find<Place>(kPlaces, a_n); }
    template <> std::optional<Arrangement> FromName<Arrangement>(std::string_view a_n) { return Find<Arrangement>(kArrangements, a_n); }
    template <> std::optional<Line> FromName<Line>(std::string_view a_n) { return Find<Line>(kLines, a_n); }
    template <> std::optional<Cadency> FromName<Cadency>(std::string_view a_n) { return Find<Cadency>(kCadencies, a_n); }
    template <> std::optional<Difference> FromName<Difference>(std::string_view a_n) { return Find<Difference>(kDifferences, a_n); }
    template <> std::optional<Posture> FromName<Posture>(std::string_view a_n) { return Find<Posture>(kPostures, a_n); }
    template <> std::optional<Helm> FromName<Helm>(std::string_view a_n) { return Find<Helm>(kHelms, a_n); }
    template <> std::optional<Supporters> FromName<Supporters>(std::string_view a_n) { return Find<Supporters>(kSupporters, a_n); }
    template <> std::optional<Hold> FromName<Hold>(std::string_view a_n) { return Find<Hold>(kHolds, a_n); }
    template <> std::optional<Augmentation> FromName<Augmentation>(std::string_view a_n) { return Find<Augmentation>(kAugmentations, a_n); }
    template <> std::optional<Marshal> FromName<Marshal>(std::string_view a_n) { return Find<Marshal>(kMarshals, a_n); }

    Tincture CadencyTincture(const Arms& a)
    {
        // DHR-103: quartered, the mark lies at the top of the whole shield across the first and second quarters: kept
        // against what is at the top of each (its chief, or its field's tinctures). Where only a fur would keep the rule
        // (a metal and a colour under it), argent, as the player chose over ermine; the first coat's own choice when
        // not even a fur would
        if (a.marshal != Marshal::None && a.quartered.size() == 1) {
            std::vector<Tincture> under;
            for (const Arms* coat : { &a, &a.quartered[0] }) {
                if (const auto* chief = coat->Find(OrdinaryType::Chief)) {
                    under.push_back(chief->tincture);
                    continue;
                }
                under.push_back(coat->tinctures[0]);
                if (coat->division != Division::Plain) under.push_back(coat->tinctures[1]);
            }
            const auto keeps = [&](Tincture t) { return std::ranges::all_of(under, [&](Tincture u) { return IsFur(u) ? t != Tincture::Argent && t != u : !Clash(t, u); }); };
            for (const auto t : { Tincture::Argent, Tincture::Gules, Tincture::Or, Tincture::Azure, Tincture::Sable, Tincture::Vert, Tincture::Purpure })
                if (keeps(t)) return t;
            if (keeps(Tincture::Ermine)) return Tincture::Argent;
            Arms first = a;
            first.marshal = Marshal::None;
            first.quartered.clear();
            return CadencyTincture(first);
        }
        const auto* chief = a.Find(OrdinaryType::Chief);
        const auto  under = chief ? chief->tincture : a.tinctures[0];
        for (const auto t : { Tincture::Argent, Tincture::Gules, Tincture::Or })
            if (IsFur(under) ? t != Tincture::Argent : !Clash(t, under)) return t;
        return Tincture::Argent;
    }

    Cadency BirthMark(int a_order)
    {
        if (a_order <= 0) return Cadency::None;
        const int last = static_cast<int>(Cadency::kCount) - 1;
        return static_cast<Cadency>(std::min(a_order, last));
    }

    Arms ChildArms(const Arms& a_family, int a_order)
    {
        Arms a = a_family;
        a.cadency = BirthMark(a_order);
        return a;
    }

    Arms Differenced(const Arms& a_arms, Difference a_difference)
    {
        Arms a = a_arms;
        switch (a_difference) {
        case Difference::Label: a.cadency = Cadency::Label; break;
        case Difference::Crescent: a.cadency = Cadency::Crescent; break;
        case Difference::Mullet: a.cadency = Cadency::Mullet; break;
        case Difference::Bordure: {
            const auto* chief = a.Find(OrdinaryType::Chief);
            auto        it = std::ranges::find_if(a.ordinaries, [](const Ordinary& o) { return o.type == OrdinaryType::Bordure; });
            const auto  had = it != a.ordinaries.end() ? std::optional(it->tincture) : std::nullopt;
            Tincture    pick = Tincture::Argent;
            // the furs last: they go with metals and colours alike, so there is always one
            for (const auto t : { Tincture::Argent, Tincture::Or, Tincture::Gules, Tincture::Azure, Tincture::Sable, Tincture::Vert, Tincture::Ermine, Tincture::Vair }) {
                const bool onField = a.division == Division::Plain ? !Clash(t, a.tinctures[0]) : t != a.tinctures[0] && t != a.tinctures[1];
                if (onField && t != had && (!chief || t != chief->tincture)) { pick = t; break; }
            }
            if (it != a.ordinaries.end()) it->tincture = pick;
            else if (a.ordinaries.size() < Arms::kMaxOrdinaries) a.ordinaries.push_back({ OrdinaryType::Bordure, pick, Line::Straight });
            break;
        }
        default: break;
        }
        return a;
    }

    bool IsMetal(Tincture a_t) { return a_t == Tincture::Or || a_t == Tincture::Argent; }
    bool IsFur(Tincture a_t) { return a_t == Tincture::Ermine || a_t == Tincture::Vair || a_t == Tincture::Potent; }
    bool Clash(Tincture a, Tincture b) { return a == b || (!IsFur(a) && !IsFur(b) && IsMetal(a) == IsMetal(b)); }
    bool TakesLine(Division a_d) { return a_d != Division::Plain && a_d != Division::Gyronny && a_d != Division::Chequy; }
    bool TakesLine(OrdinaryType a_o) { return a_o != OrdinaryType::Bordure && a_o != OrdinaryType::Canton; }
    bool IsMultiPart(Division a_d)
    {
        return a_d == Division::Gyronny || a_d == Division::Paly || a_d == Division::Barry || a_d == Division::Chequy || a_d == Division::Bendy ||
               a_d == Division::BendySinister;
    }
    bool IsMain(OrdinaryType a_o) { return a_o != OrdinaryType::Chief && a_o != OrdinaryType::Bordure && a_o != OrdinaryType::Canton; }

    int CountAround(OrdinaryType a_main)
    {
        switch (a_main) {
        case OrdinaryType::Fess: return 3;
        case OrdinaryType::Pale: return 2;
        case OrdinaryType::Pile: return 2;   // DHR-17: one each side of it
        case OrdinaryType::Pall: return 3;   // in its three openings
        case OrdinaryType::Bars: return 3;          // as round a fess
        case OrdinaryType::Chevronels: return 3;    // as round a chevron
        case OrdinaryType::Bendlets: return 2;      // as beside a bend
        case OrdinaryType::Bend: return 2;
        case OrdinaryType::Chevron: return 3;
        case OrdinaryType::Cross: return 4;
        case OrdinaryType::Saltire: return 4;
        default: return 1;
        }
    }

    int CountOf(Arrangement a_arrangement)
    {
        switch (a_arrangement) {
        case Arrangement::Single: return 1;
        case Arrangement::Two: return 2;
        case Arrangement::InOrle: return 8;
        case Arrangement::Seme: return 1;  // powdered over the field: as many as fit, one in the codes
        default: return 3;
        }
    }

    int MaxCount(Arrangement a_arrangement) { return a_arrangement == Arrangement::InOrle ? 8 : 4; }

    bool CanBeArmed(Charge a_charge) { return a_charge == Charge::WolfRampant || a_charge == Charge::BearRampant || a_charge == Charge::SabreCatRampant; }
    bool CanBeLangued(Charge a_charge) { return CanBeArmed(a_charge); }
    bool CanBeCrowned(Charge a_charge) { return CanBeArmed(a_charge); }
    bool CanHold(Charge a_beast, Charge a_item) { return CanBeArmed(a_beast) && (a_item == Charge::Sword || a_item == Charge::Axe); }

    std::string PackIdOf(std::string_view a_text)
    {
        const auto slash = a_text.find('/');
        if (slash == std::string_view::npos) return {};
        const auto pack = a_text.substr(0, slash), name = a_text.substr(slash + 1);
        if (pack.empty() || name.empty() || PackSlug(pack) != pack || PackSlug(name) != name) return {};
        return std::string(a_text);
    }

    bool HasPosture(Charge a_charge, Posture a_posture)
    {
        if (a_posture == Posture::Rampant) return true;
        if (a_charge < Charge::WolfRampant || a_charge > Charge::Goat) return false;
        return !(a_charge == Charge::BearRampant && a_posture == Posture::Passant) && !(a_charge == Charge::MammothRampant && a_posture == Posture::Statant);
    }

    const Ordinary* Arms::Find(OrdinaryType a_type) const
    {
        const auto it = std::ranges::find(ordinaries, a_type, &Ordinary::type);
        return it == ordinaries.end() ? nullptr : &*it;
    }

    const Ordinary* Arms::Main() const
    {
        const auto it = std::ranges::find_if(ordinaries, [](const Ordinary& o) { return IsMain(o.type); });
        return it == ordinaries.end() ? nullptr : &*it;
    }

    const ChargeGroup* Arms::Group(Place a_place) const
    {
        const auto it = std::ranges::find(groups, a_place, &ChargeGroup::place);
        return it == groups.end() ? nullptr : &*it;
    }

    std::vector<std::string> Structure(const Arms& a)
    {
        std::vector<std::string> out;
        if (!a.paint.empty() && (a.paint.size() != kPaintBytes || a.division != Division::Plain || IsFur(a.tinctures[0]) ||
                                 !a.groups.empty() || std::ranges::any_of(a.ordinaries, [](const Ordinary& o) { return o.type != OrdinaryType::Bordure; })))
            out.emplace_back("paint");
        if (a.ordinaries.size() > Arms::kMaxOrdinaries) out.emplace_back("ordinaries");
        int mains = 0;
        for (std::size_t i = 0; i < a.ordinaries.size(); ++i) {
            if (IsMain(a.ordinaries[i].type)) ++mains;
            for (std::size_t j = 0; j < i; ++j)
                if (a.ordinaries[j].type == a.ordinaries[i].type) out.emplace_back("duplicate-ordinary");
        }
        if (mains > 1) out.emplace_back("two-main-ordinaries");
        if ((a.thane ? 1 : 0) + (a.augmentation ? 1 : 0) + (a.Find(OrdinaryType::Canton) ? 1 : 0) > 1) out.emplace_back("two-cantons");
        for (const auto& g : a.groups)  // DHR-23
            if (!g.drawn.empty() && (!DrawnValid(g.drawn) || !g.pack.empty())) out.emplace_back("drawn");
        if (a.groups.size() > Arms::kMaxGroups) out.emplace_back("groups");
        // DHR-99: one other coat when marshalled, none otherwise; neither painted, the other never marshalled itself
        if (a.marshal == Marshal::None ? !a.quartered.empty()
                                       : a.quartered.size() != 1 || !a.paint.empty() || a.quartered[0].marshal != Marshal::None || !a.quartered[0].quartered.empty() ||
                                             !a.quartered[0].paint.empty() || !Structure(a.quartered[0]).empty())
            out.emplace_back("marshal");
        for (std::size_t i = 0; i < a.groups.size(); ++i) {
            const auto& g = a.groups[i];
            for (std::size_t j = 0; j < i; ++j)
                if (a.groups[j].place == g.place) out.emplace_back("duplicate-place");
            if (g.place == Place::OnChief) {
                if (!a.Find(OrdinaryType::Chief)) out.emplace_back("on-chief-without-chief");
                if (g.count != 1 && g.count != 3) out.emplace_back("count");
                if (g.counterchanged) out.emplace_back("counterchanged-on-plain");
            } else {
                const auto* main = a.Main();
                const int   want = main ? CountAround(main->type) : CountOf(g.arrangement);
                if (g.count != want) out.emplace_back("count");
                if (g.counterchanged && a.division == Division::Plain) out.emplace_back("counterchanged-on-plain");
            }
        }
        return out;
    }

    std::vector<std::string> Problems(const Arms& a)
    {
        std::vector<std::string> out;
        if (!a.paint.empty()) return out;
        const bool plain = a.division == Division::Plain;
        const auto t0 = a.tinctures[0], t1 = a.tinctures[1];
        if (!plain && Clash(t0, t1)) out.emplace_back("field-same-class");
        // against the field: no clash on a plain field (furs go with anything), neither of its tinctures on a divided one
        const auto onField = [&](Tincture t) { return plain ? !Clash(t, t0) : (t != t0 && t != t1); };
        for (const auto& o : a.ordinaries)
            if (!onField(o.tincture)) out.emplace_back("ordinary-on-field:" + std::string(Name(o.type)));
        if (const auto* g = a.Group(Place::Field); g && !(g->counterchanged && !plain) && !onField(g->tincture)) out.emplace_back("charges-on-field");
        const auto* chief = a.Find(OrdinaryType::Chief);
        if (const auto* g = a.Group(Place::OnChief); g && chief && Clash(g->tincture, chief->tincture)) out.emplace_back("charges-on-chief");
        if (const auto* b = a.Find(OrdinaryType::Bordure); b && chief && b->tincture == chief->tincture) out.emplace_back("bordure-on-chief");
        if (a.marshal != Marshal::None && a.quartered.size() == 1)  // DHR-99: the other coat's, as "2:" for its quarters
            for (const auto& p : Problems(a.quartered[0])) out.push_back("2:" + p);
        return out;
    }

    json::Value ToJson(const Arms& a)
    {
        using json::Value;
        auto field = Value::Obj();
        field.Set("division", Value::Str(std::string(Name(a.division))));
        field.Set("line", Value::Str(std::string(Name(a.line))));
        auto tinctures = Value::Arr();
        tinctures.Push(Value::Str(std::string(Name(a.tinctures[0]))));
        if (a.division != Division::Plain) tinctures.Push(Value::Str(std::string(Name(a.tinctures[1]))));
        field.Set("tinctures", std::move(tinctures));

        auto ordinaries = Value::Arr();
        for (const auto& o : a.ordinaries) {
            auto item = Value::Obj();
            item.Set("type", Value::Str(std::string(Name(o.type))));
            item.Set("line", Value::Str(std::string(Name(o.line))));
            item.Set("tincture", Value::Str(std::string(Name(o.tincture))));
            ordinaries.Push(std::move(item));
        }

        auto charges = Value::Arr();
        for (const auto& g : a.groups) {
            auto item = Value::Obj();
            item.Set("id", Value::Str(!g.drawn.empty() ? std::string("drawn") : g.pack.empty() ? std::string(Name(g.charge)) : "pack:" + g.pack));  // DHR-51: "pack:beasts/griffin"
            if (!g.drawn.empty()) item.Set("drawn", Value::Str(DrawnHex(g.drawn)));  // DHR-23: the drawing, 256 hex digits
            if (g.counterchanged) item.Set("counterchanged", Value::Boolean(true));
            else item.Set("tincture", Value::Str(std::string(Name(g.tincture))));
            item.Set("count", Value::Num(g.count));
            item.Set("arrangement", Value::Str(std::string(Name(g.arrangement))));
            item.Set("place", Value::Str(std::string(Name(g.place))));
            if (g.armed) item.Set("armed", Value::Str(std::string(Name(*g.armed))));
            if (g.langued) item.Set("langued", Value::Str(std::string(Name(*g.langued))));
            if (g.crowned) item.Set("crowned", Value::Str(std::string(Name(*g.crowned))));
            if (g.holding) {
                auto held = Value::Obj();
                held.Set("id", Value::Str(std::string(Name(*g.holding))));
                held.Set("tincture", Value::Str(std::string(Name(g.held))));
                item.Set("holding", std::move(held));
            }
            if (g.posture != Posture::Rampant) item.Set("posture", Value::Str(std::string(Name(g.posture))));
            if (!g.placed.empty()) {
                auto placed = Value::Arr();
                for (const auto& p : g.placed) {
                    auto one = Value::Obj();
                    one.Set("x", Value::Num(p.dx));
                    one.Set("y", Value::Num(p.dy));
                    one.Set("size", Value::Num(p.size));
                    placed.Push(std::move(one));
                }
                item.Set("placed", std::move(placed));
            }
            charges.Push(std::move(item));
        }

        auto root = Value::Obj();
        if (a.cadency != Cadency::None) root.Set("cadency", Value::Str(std::string(Name(a.cadency))));
        if (a.thane) root.Set("thane", Value::Str(std::string(Name(*a.thane))));  // DHR-20
        if (a.augmentation) root.Set("augmentation", Value::Str(std::string(Name(*a.augmentation))));
        // DHR-50: only when something round the shield isn't the default, so other arms keep their JSON
        if (!a.achievement.Default()) {
            const auto& x = a.achievement;
            auto        ach = Value::Obj();
            ach.Set("helm", Value::Str(std::string(Name(x.helm))));
            if (x.crest) {
                auto crest = Value::Obj();
                crest.Set("id", Value::Str(std::string(Name(*x.crest))));
                crest.Set("tincture", Value::Str(std::string(Name(x.crestTincture))));
                ach.Set("crest", std::move(crest));
            }
            ach.Set("supporters", Value::Str(std::string(Name(x.supporters))));
            ach.Set("motto", Value::Str(x.motto));
            root.Set("achievement", std::move(ach));
        }
        root.Set("v", Value::Num(Arms::kVersion));
        root.Set("shape", Value::Str(std::string(Name(a.shape))));
        root.Set("field", std::move(field));
        if (!a.paint.empty()) root.Set("paint", Value::Str(DrawnHex(a.paint)));
        root.Set("ordinaries", std::move(ordinaries));
        root.Set("charges", std::move(charges));
        if (a.marshal != Marshal::None && a.quartered.size() == 1) {  // DHR-99
            auto marshal = Value::Obj();
            marshal.Set("kind", Value::Str(std::string(Name(a.marshal))));
            marshal.Set("arms", ToJson(a.quartered[0]));
            root.Set("marshal", std::move(marshal));
        }
        return root;
    }

    std::optional<Arms> FromJson(const json::Value& j, std::string* a_why)
    {
        Arms a;
        const auto name = [](const json::Value& v) { return v.IsString() ? std::string_view(v.AsString()) : std::string_view(); };
        if (!j.IsObject()) return Fail(a_why, "not an object"), std::nullopt;
        if (j["v"].AsNumber(-1) != Arms::kVersion) return Fail(a_why, "unknown version"), std::nullopt;

        const auto shape = FromName<Shape>(name(j["shape"]));
        if (!shape) return Fail(a_why, "unknown shape"), std::nullopt;
        a.shape = *shape;

        const auto& field = j["field"];
        const auto  division = FromName<Division>(name(field["division"]));
        if (!division) return Fail(a_why, "unknown division"), std::nullopt;
        a.division = *division;
        if (!field["line"].IsNull()) {
            const auto line = FromName<Line>(name(field["line"]));
            if (!line) return Fail(a_why, "unknown line"), std::nullopt;
            a.line = *line;
        }
        const auto& tinctures = field["tinctures"];
        const std::size_t need = a.division == Division::Plain ? 1 : 2;
        if (tinctures.Size() < need) return Fail(a_why, "field tinctures"), std::nullopt;
        for (std::size_t i = 0; i < need; ++i) {
            const auto t = FromName<Tincture>(name(tinctures[i]));
            if (!t) return Fail(a_why, "unknown tincture"), std::nullopt;
            a.tinctures[i] = *t;
        }

        if (const auto& paint = j["paint"]; !paint.IsNull()) {
            auto grid = PaintFromHex(name(paint));
            if (!grid) return Fail(a_why, "paint"), std::nullopt;
            a.paint = std::move(*grid);
        }

        const auto& ordinaries = j["ordinaries"];
        if (!ordinaries.IsNull() && !ordinaries.IsArray()) return Fail(a_why, "ordinaries"), std::nullopt;
        if (ordinaries.Size() > Arms::kMaxOrdinaries) return Fail(a_why, "too many ordinaries"), std::nullopt;
        for (const auto& o : ordinaries.Items()) {
            const auto type = FromName<OrdinaryType>(name(o["type"]));
            const auto tincture = FromName<Tincture>(name(o["tincture"]));
            if (!type || !tincture) return Fail(a_why, "unknown ordinary"), std::nullopt;
            Ordinary ordinary{ *type, *tincture };
            if (!o["line"].IsNull()) {
                const auto line = FromName<Line>(name(o["line"]));
                if (!line) return Fail(a_why, "unknown line"), std::nullopt;
                ordinary.line = *line;
            }
            a.ordinaries.push_back(ordinary);
        }

        const auto& charges = j["charges"];
        if (!charges.IsNull() && !charges.IsArray()) return Fail(a_why, "charges"), std::nullopt;
        if (charges.Size() > Arms::kMaxGroups) return Fail(a_why, "too many charge groups"), std::nullopt;
        for (const auto& c : charges.Items()) {
            ChargeGroup g;
            const auto  id = name(c["id"]);
            if (id == "drawn") {
                // DHR-23: a charge the player drew, its cells in hex
                auto bits = c["drawn"].IsString() ? DrawnFromHex(c["drawn"].AsString()) : std::nullopt;
                if (!bits || !DrawnValid(*bits)) return Fail(a_why, "drawn"), std::nullopt;
                g.drawn = std::move(*bits);
                g.charge = Charge::Tower;
            } else if (id.starts_with("pack:")) {
                // DHR-51: a pack's charge, by its pack and name; drawn as a stand-in when the pack isn't loaded
                g.pack = PackIdOf(id.substr(5));
                if (g.pack.empty()) return Fail(a_why, "unknown pack charge"), std::nullopt;
                g.charge = Charge::Tower;
            } else {
                const auto charge = FromName<Charge>(id);
                if (!charge) return Fail(a_why, "unknown charge"), std::nullopt;
                g.charge = *charge;
            }
            g.counterchanged = c["counterchanged"].AsBool(false);
            if (!g.counterchanged) {
                const auto t = FromName<Tincture>(name(c["tincture"]));
                if (!t) return Fail(a_why, "unknown charge tincture"), std::nullopt;
                g.tincture = *t;
            }
            const auto arrangement = c["arrangement"].IsNull() ? std::optional(Arrangement::Single) : FromName<Arrangement>(name(c["arrangement"]));
            const auto place = c["place"].IsNull() ? std::optional(Place::Field) : FromName<Place>(name(c["place"]));
            if (!arrangement || !place) return Fail(a_why, "unknown arrangement or place"), std::nullopt;
            const double count = c["count"].AsNumber(1);
            if (count < 1 || count > MaxCount(*arrangement) || count != static_cast<int>(count)) return Fail(a_why, "charge count"), std::nullopt;
            g.count = static_cast<int>(count);
            g.arrangement = *arrangement;
            g.place = *place;
            // DHR-18: a tincture for the claws and teeth, and for the tongue; never a fur
            for (const auto& [key, slot] : { std::pair{ "armed", &g.armed }, std::pair{ "langued", &g.langued }, std::pair{ "crowned", &g.crowned } }) {
                if (c[key].IsNull()) continue;
                const auto t = FromName<Tincture>(name(c[key]));
                if (!t || IsFur(*t)) return Fail(a_why, std::string("unknown ") + key + " tincture"), std::nullopt;
                *slot = *t;
            }
            if (const auto& held = c["holding"]; !held.IsNull()) {
                const auto item = held.IsObject() ? FromName<Charge>(name(held["id"])) : std::nullopt;
                const auto t = held.IsObject() ? FromName<Tincture>(name(held["tincture"])) : std::nullopt;
                if (!item || !t || IsFur(*t)) return Fail(a_why, "holding"), std::nullopt;
                g.holding = *item;
                g.held = *t;
            }
            if (const auto& posture = c["posture"]; !posture.IsNull()) {
                const auto p = FromName<Posture>(name(posture));
                if (!p) return Fail(a_why, "unknown posture"), std::nullopt;
                g.posture = *p;
            }
            const auto& placed = c["placed"];
            if (!placed.IsNull()) {
                if (!placed.IsArray() || placed.Size() > static_cast<std::size_t>(MaxCount(g.arrangement))) return Fail(a_why, "placed"), std::nullopt;
                for (const auto& p : placed.Items()) {
                    if (!p.IsObject()) return Fail(a_why, "placed"), std::nullopt;
                    const auto whole = [&](std::string_view a_key, double a_default) { return static_cast<int>(std::lround(p[std::string(a_key)].AsNumber(a_default))); };
                    g.placed.push_back({ whole("x", 0), whole("y", 0), whole("size", 100) });
                }
            }
            a.groups.push_back(g);
        }

        if (!j["cadency"].IsNull()) {
            const auto cadency = j["cadency"].IsString() ? FromName<Cadency>(j["cadency"].AsString()) : std::nullopt;
            if (!cadency) return Fail(a_why, "cadency"), std::nullopt;
            a.cadency = *cadency;
        }
        if (!j["thane"].IsNull()) {
            const auto hold = j["thane"].IsString() ? FromName<Hold>(j["thane"].AsString()) : std::nullopt;
            if (!hold) return Fail(a_why, "thane"), std::nullopt;
            a.thane = *hold;
        }
        if (!j["augmentation"].IsNull()) {
            const auto aug = j["augmentation"].IsString() ? FromName<Augmentation>(j["augmentation"].AsString()) : std::nullopt;
            if (!aug) return Fail(a_why, "augmentation"), std::nullopt;
            a.augmentation = *aug;
        }
        if (const auto& ach = j["achievement"]; !ach.IsNull()) {
            if (!ach.IsObject()) return Fail(a_why, "achievement"), std::nullopt;
            auto& x = a.achievement;
            if (!ach["helm"].IsNull()) {
                const auto helm = FromName<Helm>(name(ach["helm"]));
                if (!helm) return Fail(a_why, "unknown helm"), std::nullopt;
                x.helm = *helm;
            }
            if (const auto& crest = ach["crest"]; !crest.IsNull()) {
                const auto id = crest.IsObject() ? FromName<Charge>(name(crest["id"])) : std::nullopt;
                const auto t = crest.IsObject() ? FromName<Tincture>(name(crest["tincture"])) : std::nullopt;
                if (!id || !t) return Fail(a_why, "crest"), std::nullopt;
                x.crest = *id;
                x.crestTincture = *t;
            }
            if (!ach["supporters"].IsNull()) {
                const auto supporters = FromName<Supporters>(name(ach["supporters"]));
                if (!supporters) return Fail(a_why, "unknown supporters"), std::nullopt;
                x.supporters = *supporters;
            }
            if (ach["motto"].IsString()) x.motto = ach["motto"].AsString().substr(0, 400);
        }
        // DHR-99: {"marshal": {"kind": "quarterlySpouse" | "quarterlyCopy", "arms": {...}}}
        if (const auto& marshal = j["marshal"]; !marshal.IsNull()) {
            const auto kind = FromName<Marshal>(name(marshal["kind"]));
            if (!kind || *kind == Marshal::None || !marshal["arms"]["marshal"].IsNull()) return Fail(a_why, "marshal"), std::nullopt;
            auto other = FromJson(marshal["arms"], a_why);
            if (!other) return std::nullopt;
            a.marshal = *kind;
            a.quartered = { std::move(*other) };
        }
        if (const auto problems = Structure(a); !problems.empty()) return Fail(a_why, "malformed: " + problems.front()), std::nullopt;
        Normalise(a);
        return a;
    }

    std::string CleanMotto(std::string_view a_text)
    {
        std::string out;
        for (const char c : a_text)
            if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F) out += c;
        // at most kMaxMotto bytes, never cutting a character of UTF-8 in two
        if (out.size() > Achievement::kMaxMotto) {
            std::size_t cut = Achievement::kMaxMotto;
            while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut;
            out.resize(cut);
        }
        while (!out.empty() && out.back() == ' ') out.pop_back();
        while (!out.empty() && out.front() == ' ') out.erase(out.begin());
        return out;
    }

    void Normalise(Arms& a)
    {
        // DHR-99: the other coat normalised as any arms; nothing kept when the arms aren't marshalled
        if (a.marshal == Marshal::None) a.quartered.clear();
        for (auto& other : a.quartered) Normalise(other);
        // DHR-50: the motto cleaned; a crest never in a fur (it stands on its own, with no field under it)
        a.achievement.motto = CleanMotto(a.achievement.motto);
        if (!a.achievement.crest || IsFur(a.achievement.crestTincture)) a.achievement.crestTincture = Tincture::Or;
        if (!TakesLine(a.division)) a.line = Line::Straight;
        for (auto& o : a.ordinaries)
            if (!TakesLine(o.type)) o.line = Line::Straight;
        if (a.division == Division::Plain) a.tinctures[1] = IsMetal(a.tinctures[0]) ? Tincture::Azure : Tincture::Argent;
        const bool main = a.Main() != nullptr;
        for (auto& g : a.groups) {
            if (g.counterchanged) g.tincture = Tincture::Argent;
            if (g.place == Place::OnChief) g.arrangement = g.count == 3 ? Arrangement::InFess : Arrangement::Single;
            else if (main) g.arrangement = Arrangement::Single;
            // placements belong to this many charges; clamped, and none at all when they move nothing
            // a semé is not placed by hand: its charges are a pattern, not a count
            if (static_cast<int>(g.placed.size()) != g.count || g.arrangement == Arrangement::Seme) g.placed.clear();
            for (auto& p : g.placed) {
                p.dx = std::clamp(p.dx, -Placed::kMaxShift, Placed::kMaxShift);
                p.dy = std::clamp(p.dy, -Placed::kMaxShift, Placed::kMaxShift);
                p.size = std::clamp(p.size, Placed::kMinSize, Placed::kMaxSize);
            }
            if (std::ranges::all_of(g.placed, [](const Placed& p) { return p == Placed{}; })) g.placed.clear();
            // DHR-51: a pack's charge: an id it can be, and nothing a built-in charge has (a posture, a crown, something
            // held). It may have claws and a tongue: kept unless its pack is loaded and says it has none.
            g.pack = PackIdOf(g.pack);
            std::shared_ptr<const PackCharge> fromPack;
            if (!g.drawn.empty() && g.pack.empty()) {
                // DHR-23: a drawn charge: nothing a built-in charge has, no claws or tongue either
                g.charge = Charge::Tower;
                g.posture = Posture::Rampant;
                g.crowned.reset();
                g.holding.reset();
                g.armed.reset();
                g.langued.reset();
            }
            if (!g.pack.empty()) {
                g.charge = Charge::Tower;
                g.posture = Posture::Rampant;
                g.crowned.reset();
                g.holding.reset();
                fromPack = PackRegistry::Global().Find(g.pack);
            }
            const bool armable = g.pack.empty() ? CanBeArmed(g.charge) : !fromPack || fromPack->armed;
            const bool languable = g.pack.empty() ? CanBeLangued(g.charge) : !fromPack || fromPack->langued;
            // armed and langued only where the drawing has claws or a tongue, and only when it says something
            if (!armable || (g.armed && !g.counterchanged && *g.armed == g.tincture)) g.armed.reset();
            if (!languable || (g.langued && !g.counterchanged && *g.langued == g.tincture)) g.langued.reset();
            if (!CanBeCrowned(g.charge)) g.crowned.reset();
            if (g.holding && !CanHold(g.charge, *g.holding)) g.holding.reset();
            if (!g.holding) g.held = Tincture::Or;
            if (!HasPosture(g.charge, g.posture)) g.posture = Posture::Rampant;
        }
    }

    std::optional<Arms> FromJson(std::string_view a_text, std::string* a_why)
    {
        const auto j = json::Parse(a_text);
        if (!j) {
            Fail(a_why, "not JSON");
            return std::nullopt;
        }
        return FromJson(*j, a_why);
    }
}
