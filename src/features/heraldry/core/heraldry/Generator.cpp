#include "core/heraldry/Generator.h"

#include <algorithm>
#include <array>
#include <map>

namespace dovah::heraldry
{
    namespace
    {
        constexpr std::array<Tincture, 2> kMetals{ Tincture::Or, Tincture::Argent };
        constexpr std::array<Tincture, 5> kColours{ Tincture::Gules, Tincture::Azure, Tincture::Vert, Tincture::Sable, Tincture::Purpure };

        // heater, kite, round, imperial, banner
        constexpr std::array<double, 5> kShapeWeights{ 34, 14, 20, 16, 16 };
        // plain, per pale, per fess, per bend, per bend sinister, quarterly, per chevron, gyronny, paly, barry, chequy
        constexpr std::array<double, 11> kDivisionWeights{ 30, 10, 8, 8, 4, 8, 6, 4, 5, 5, 4 };
        // none, fess, pale, bend, chevron, cross, saltire
        constexpr std::array<OrdinaryType, 6> kMains{ OrdinaryType::Fess, OrdinaryType::Pale, OrdinaryType::Bend, OrdinaryType::Chevron, OrdinaryType::Cross, OrdinaryType::Saltire };
        constexpr std::array<double, 7> kMainOnPlain{ 30, 10, 7, 10, 10, 6, 5 };
        constexpr std::array<double, 7> kMainOnDivided{ 60, 4, 3, 4, 4, 3, 2 };
        // single, two, three (two and one), in pale, in fess
        constexpr std::array<double, 5> kArrangementWeights{ 60, 8, 22, 5, 5 };

        bool OtherClass(Tincture a, Tincture b) { return IsMetal(a) != IsMetal(b); }

        // a tincture of one class, leaning to the leanings' choices three times in four, avoiding some
        Tincture TinctureOf(Random& r, bool a_metal, const Leanings& a_lean, std::span<const Tincture> a_avoid = {})
        {
            std::vector<Tincture> pool, lean;
            for (const auto t : a_metal ? std::span<const Tincture>(kMetals) : std::span<const Tincture>(kColours))
                if (std::ranges::find(a_avoid, t) == a_avoid.end()) pool.push_back(t);
            for (const auto t : a_metal ? a_lean.metals : a_lean.colours)
                if (std::ranges::find(pool, t) != pool.end()) lean.push_back(t);
            if (!lean.empty() && r.Next() < 0.75) return r.Pick<Tincture>(lean);
            if (pool.empty()) return a_metal ? Tincture::Or : Tincture::Gules;
            return r.Pick<Tincture>(pool);
        }

        Tincture NotIn(Random& r, std::span<const Tincture> a_avoid)
        {
            std::vector<Tincture> pool;
            for (int i = 0; i < kBaseTinctures; ++i)  // never a fur: rolls and seeds are what they were
                if (std::ranges::find(a_avoid, static_cast<Tincture>(i)) == a_avoid.end()) pool.push_back(static_cast<Tincture>(i));
            return r.Pick<Tincture>(pool);
        }

        // on the field: the other class on a plain field, neither of its tinctures on a divided one
        Tincture OnField(Random& r, const Arms& a, const Leanings& a_lean, std::span<const Tincture> a_alsoAvoid = {})
        {
            if (a.division == Division::Plain) {
                std::vector<Tincture> avoid(a_alsoAvoid.begin(), a_alsoAvoid.end());
                return TinctureOf(r, !IsMetal(a.tinctures[0]), a_lean, avoid);
            }
            std::vector<Tincture> avoid{ a.tinctures[0], a.tinctures[1] };
            avoid.insert(avoid.end(), a_alsoAvoid.begin(), a_alsoAvoid.end());
            return NotIn(r, avoid);
        }

        Charge PickOne(Random& r, const Leanings& a_lean)
        {
            if (!a_lean.charges.empty()) return r.Pick<Charge>(a_lean.charges);
            // the charges before DHR-50 only: a new charge is chosen, never drawn, so rolls and seeds (and followers'
            // generated arms) stay what they were
            return static_cast<Charge>(static_cast<std::size_t>(r.Next() * static_cast<int>(Charge::Elk)));
        }

        // DHR-20: a charge not earned yet is drawn again (nothing barred: the very same draw as before)
        Charge PickCharge(Random& r, const Leanings& a_lean)
        {
            auto c = PickOne(r, a_lean);
            for (int i = 0; i < 40 && std::ranges::find(a_lean.barred, c) != a_lean.barred.end(); ++i) c = PickOne(r, i < 20 ? a_lean : Leanings{});
            return c;
        }

        Arms Draw(Random& r, const Arms& a_base, const Locks& a_locks, const Leanings& a_lean)
        {
            Arms a = a_base;
            if (!a_locks.shape) a.shape = static_cast<Shape>(r.Weighted(kShapeWeights));
            const bool wasPlain = a_base.division == Division::Plain;
            if (!a_locks.field) {
                a.division = static_cast<Division>(r.Weighted(kDivisionWeights));
                a.line = Line::Straight;  // a kept line goes only with a kept field
            }
            const bool plain = a.division == Division::Plain;

            if (!a_locks.tinctures) {
                // the leaning's class three times in four, otherwise either
                bool metal = r.Next() < 0.5;
                if (a_lean.first != Leanings::First::Either && r.Next() < 0.75) metal = a_lean.first == Leanings::First::Metal;
                a.tinctures[0] = TinctureOf(r, metal, a_lean);
                a.tinctures[1] = TinctureOf(r, !metal, a_lean);
            } else if (!plain && wasPlain) {
                // locked tinctures, and the field became divided: the second is the other class
                a.tinctures[1] = TinctureOf(r, !IsMetal(a.tinctures[0]), a_lean);
            }

            if (!a_locks.ordinaries) {
                a.ordinaries.clear();
                a.thane.reset();  // DHR-20: a Thane's canton is kept as the canton is, with the ordinaries
                a.augmentation.reset();  // and so is a canton of honour
                const bool multi = IsMultiPart(a.division);
                if (!multi) {
                    const auto pick = r.Weighted(plain ? kMainOnPlain : kMainOnDivided);
                    if (pick > 0) a.ordinaries.push_back({ kMains[pick - 1], OnField(r, a, a_lean) });
                }
                if (r.Next() < (plain ? 0.2 : 0.15)) a.ordinaries.push_back({ OrdinaryType::Chief, OnField(r, a, a_lean) });
                if (r.Next() < (multi ? 0.2 : 0.14)) {
                    std::vector<Tincture> avoid;
                    if (const auto* chief = a.Find(OrdinaryType::Chief)) avoid.push_back(chief->tincture);
                    a.ordinaries.push_back({ OrdinaryType::Bordure, OnField(r, a, a_lean, avoid) });
                }
            }
            const auto* main = a.Main();
            const auto* chief = a.Find(OrdinaryType::Chief);

            // the field group
            const auto field = std::ranges::find(a.groups, Place::Field, &ChargeGroup::place);
            if (!a_locks.fieldCharges || field == a.groups.end()) {
                if (field != a.groups.end()) a.groups.erase(field);
                const double chance = IsMultiPart(a.division) ? 0.3 : main ? 0.55 : 0.85;
                if (a_lean.alwaysCharge || r.Next() < chance) {
                    ChargeGroup g;
                    g.place = Place::Field;
                    g.charge = PickCharge(r, a_lean);
                    if (main) g.count = CountAround(main->type);
                    else {
                        g.arrangement = static_cast<Arrangement>(r.Weighted(kArrangementWeights));
                        g.count = CountOf(g.arrangement);
                    }
                    if (!plain && !IsMultiPart(a.division) && r.Next() < 0.6) g.counterchanged = true;
                    else g.tincture = OnField(r, a, a_lean);
                    a.groups.insert(a.groups.begin(), g);
                }
            } else {
                // locked: fit its count to the ordinary as it is now
                field->count = main ? CountAround(main->type) : CountOf(field->arrangement);
                if (field->counterchanged && plain) {
                    field->counterchanged = false;
                    field->tincture = OnField(r, a, a_lean);
                }
            }

            // the group on the chief
            const auto top = std::ranges::find(a.groups, Place::OnChief, &ChargeGroup::place);
            if (!a_locks.chiefCharges || top == a.groups.end() || !chief) {
                if (top != a.groups.end()) a.groups.erase(top);
                if (chief && r.Next() < 0.35) {
                    ChargeGroup g;
                    g.place = Place::OnChief;
                    Leanings barredOnly;
                    barredOnly.barred = a_lean.barred;
                    g.charge = PickCharge(r, barredOnly);
                    g.count = r.Next() < 0.7 ? 3 : 1;
                    g.tincture = TinctureOf(r, !IsMetal(chief->tincture), a_lean);
                    a.groups.push_back(g);
                }
            }
            Normalise(a);
            return a;
        }

        struct RaceInfo
        {
            Leanings::First       first;
            std::vector<Tincture> colours;
            std::vector<Tincture> metals;
            std::vector<Charge>   family;  // when no stone is known yet
        };

        // DESIGN.md §6: palettes are leanings, never fixed. The families without a stone are this team's choice.
        const std::map<std::string, RaceInfo, std::less<>>& Races()
        {
            using T = Tincture;
            using C = Charge;
            static const std::map<std::string, RaceInfo, std::less<>> races{
                { "nord", { Leanings::First::Colour, { T::Azure }, { T::Argent }, { C::Wolf, C::Axe } } },
                { "redguard", { Leanings::First::Metal, { T::Gules }, { T::Or }, { C::Sword, C::Sun } } },
                { "breton", { Leanings::First::Colour, { T::Azure }, { T::Or }, { C::Moon, C::Crown } } },
                { "imperial", { Leanings::First::Colour, { T::Gules }, { T::Or }, { C::Tower, C::Crown } } },
                { "altmer", { Leanings::First::Metal, { T::Vert }, { T::Or }, { C::Sun, C::Hawk } } },
                { "bosmer", { Leanings::First::Colour, { T::Vert }, { T::Argent }, { C::Tree, C::Hawk } } },
                { "dunmer", { Leanings::First::Colour, { T::Sable, T::Gules }, {}, { C::Moon, C::Anvil } } },
                { "orc", { Leanings::First::Colour, { T::Sable }, { T::Argent }, { C::Axe, C::Anvil } } },
                { "khajiit", { Leanings::First::Metal, { T::Sable }, { T::Or }, { C::SabreCat, C::Moon } } },
                { "argonian", { Leanings::First::Colour, { T::Vert, T::Sable }, {}, { C::Tree, C::Ship } } },
            };
            return races;
        }

        const std::map<std::string, std::string, std::less<>>& RaceKeys()
        {
            static const std::map<std::string, std::string, std::less<>> keys{
                { "Skyrim.esm|0x13746", "nord" }, { "Skyrim.esm|0x88794", "nord" },
                { "Skyrim.esm|0x13744", "imperial" }, { "Skyrim.esm|0x88844", "imperial" },
                { "Skyrim.esm|0x13741", "breton" }, { "Skyrim.esm|0x8883C", "breton" },
                { "Skyrim.esm|0x13748", "redguard" }, { "Skyrim.esm|0x88846", "redguard" },
                { "Skyrim.esm|0x13743", "altmer" }, { "Skyrim.esm|0x88840", "altmer" },
                { "Skyrim.esm|0x13749", "bosmer" }, { "Skyrim.esm|0x88884", "bosmer" },
                { "Skyrim.esm|0x13742", "dunmer" }, { "Skyrim.esm|0x8883D", "dunmer" },
                { "Skyrim.esm|0x13747", "orc" }, { "Skyrim.esm|0xA82B9", "orc" },
                { "Skyrim.esm|0x13745", "khajiit" }, { "Skyrim.esm|0x88845", "khajiit" },
                { "Skyrim.esm|0x13740", "argonian" }, { "Skyrim.esm|0x8883A", "argonian" },
            };
            return keys;
        }

        // DESIGN.md §6; the dragon is earned (§9), so no stone gives it
        const std::map<std::string, std::vector<Charge>, std::less<>>& Stones()
        {
            using C = Charge;
            static const std::map<std::string, std::vector<Charge>, std::less<>> stones{
                { "warrior", { C::Sword, C::Axe } }, { "mage", { C::Sun } }, { "thief", { C::Hawk } }, { "lord", { C::Tower } }, { "lady", { C::Tree } },
                { "steed", { C::Horse } }, { "lover", { C::Moon } }, { "atronach", { C::Anvil } }, { "apprentice", { C::Ship } }, { "ritual", { C::Bear } },
                { "serpent", { C::SabreCat } }, { "shadow", { C::Wolf } }, { "tower", { C::Crown } },
            };
            return stones;
        }
    }

    std::string_view StoneOfSpell(std::string_view a_formKey)
    {
        // editor ids doom<Stone>Ability in Skyrim.esm (1.6.1170)
        static const std::map<std::string, std::string_view, std::less<>> spells{
            { "Skyrim.esm|0xE5F4C", "warrior" }, { "Skyrim.esm|0xE5F47", "mage" }, { "Skyrim.esm|0xE5F45", "thief" },
            { "Skyrim.esm|0xE5F58", "lord" }, { "Skyrim.esm|0xE5F54", "lady" }, { "Skyrim.esm|0xE5F5E", "steed" },
            { "Skyrim.esm|0xE5F5A", "lover" }, { "Skyrim.esm|0xE5F4E", "apprentice" }, { "Skyrim.esm|0xE5F51", "atronach" },
            { "Skyrim.esm|0xE7329", "ritual" }, { "Skyrim.esm|0xE5F61", "serpent" }, { "Skyrim.esm|0xE732A", "shadow" },
            { "Skyrim.esm|0xE7328", "tower" },
        };
        const auto it = spells.find(a_formKey);
        return it == spells.end() ? std::string_view() : it->second;
    }

    std::uint32_t Hash(std::string_view a_text)
    {
        // over UTF-16 code units, as the page's charCodeAt does, for text in the Basic Multilingual Plane
        std::uint32_t h = 0x811c9dc5;
        for (std::size_t i = 0; i < a_text.size();) {
            const auto     c = static_cast<unsigned char>(a_text[i]);
            std::uint32_t  cp = c;
            std::size_t    n = 1;
            if (c >= 0xF0 && i + 3 < a_text.size()) { cp = ((c & 0x07) << 18) | ((a_text[i + 1] & 0x3F) << 12) | ((a_text[i + 2] & 0x3F) << 6) | (a_text[i + 3] & 0x3F); n = 4; }
            else if (c >= 0xE0 && i + 2 < a_text.size()) { cp = ((c & 0x0F) << 12) | ((a_text[i + 1] & 0x3F) << 6) | (a_text[i + 2] & 0x3F); n = 3; }
            else if (c >= 0xC0 && i + 1 < a_text.size()) { cp = ((c & 0x1F) << 6) | (a_text[i + 1] & 0x3F); n = 2; }
            i += n;
            const auto unit = [&](std::uint32_t u) { h ^= u; h *= 0x01000193u; };
            if (cp >= 0x10000) {
                cp -= 0x10000;
                unit(0xD800 + (cp >> 10));
                unit(0xDC00 + (cp & 0x3FF));
            } else {
                unit(cp);
            }
        }
        return h;
    }

    double Random::Next()
    {
        _state += 0x6d2b79f5u;
        std::uint32_t t = _state;
        t = (t ^ (t >> 15)) * (t | 1u);
        t ^= t + (t ^ (t >> 7)) * (t | 61u);
        return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
    }

    std::size_t Random::Weighted(std::span<const double> a_weights)
    {
        double total = 0;
        for (const auto w : a_weights)
            if (w > 0) total += w;
        double      r = Next() * total;
        std::size_t last = 0;
        for (std::size_t i = 0; i < a_weights.size(); ++i) {
            if (a_weights[i] <= 0) continue;
            last = i;
            r -= a_weights[i];
            if (r < 0) return i;
        }
        return last;
    }

    Arms Roll(Random& a_random, const Arms& a_base, const Locks& a_locks, const Leanings& a_leanings)
    {
        if (!a_base.paint.empty()) return a_base;
        Arms last = a_base;
        for (int i = 0; i < 400; ++i) {
            last = Draw(a_random, a_base, a_locks, a_leanings);
            if (Follows(last)) return last;
        }
        return last;
    }

    Leanings LeaningsFor(const Character& a_who)
    {
        Leanings   lean;
        const auto raceKey = RaceKeys().find(a_who.race);
        const auto race = Races().find(raceKey != RaceKeys().end() ? std::string_view(raceKey->second) : std::string_view(a_who.race));
        if (race != Races().end()) {
            lean.first = race->second.first;
            lean.colours = race->second.colours;
            lean.metals = race->second.metals;
            lean.charges = race->second.family;
        }
        if (const auto stone = Stones().find(a_who.stone); stone != Stones().end()) lean.charges = stone->second;
        lean.alwaysCharge = true;
        return lean;
    }

    Arms Seeded(const Character& a_who)
    {
        Random r(a_who.name + "|" + a_who.race + "|" + a_who.stone + "|" + a_who.seed);
        return Roll(r, Arms{}, Locks{}, LeaningsFor(a_who));
    }
}
