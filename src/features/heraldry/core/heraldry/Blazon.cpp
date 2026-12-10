#include "core/heraldry/Blazon.h"
#include "core/heraldry/Pack.h"

#include <algorithm>
#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace dovah::heraldry
{
    namespace
    {
        // the same words as the page's reference (blazon.js)
        constexpr std::string_view kTinctures[] = { "Or", "argent", "gules", "azure", "vert", "sable", "purpure", "ermine", "vair", "potent" };
        constexpr std::string_view kLines[] = { "", "wavy", "embattled", "indented", "engrailed", "invected", "dancetty", "nebuly", "raguly", "dovetailed" };
        static_assert(std::size(kTinctures) == static_cast<std::size_t>(Tincture::kCount));
        static_assert(std::size(kLines) == static_cast<std::size_t>(Line::kCount));
        constexpr std::string_view kFields[] = { "{1}", "per pale {1} and {2}", "per fess {1} and {2}", "per bend {1} and {2}", "per bend sinister {1} and {2}",
            "quarterly {1} and {2}", "per chevron {1} and {2}", "gyronny {1} and {2}", "paly of six {1} and {2}", "barry of six {1} and {2}", "chequy {1} and {2}",
            "per saltire {1} and {2}", "bendy of six {1} and {2}", "bendy sinister of six {1} and {2}" };
        constexpr std::string_view kOrdinaries[] = { "a chief", "a fess", "a pale", "a bend", "a chevron", "a cross", "a saltire", "a bordure", "a canton", "a pile", "a pall",
                                                     "two bars", "two chevronels", "two bendlets" };
        struct Words
        {
            std::string_view one, many;
        };
        constexpr Words kCharges[] = {
            { "a dragon displayed", "dragons displayed" },
            { "a wolf's head erased", "wolves' heads erased" },
            { "a bear passant", "bears passant" },
            { "a horse's head couped", "horses' heads couped" },
            { "a hawk displayed", "hawks displayed" },
            { "a sabre cat's head erased", "sabre cats' heads erased" },
            { "a mammoth statant", "mammoths statant" },
            { "a tree eradicated", "trees eradicated" },
            { "a sword erect", "swords erect" },
            { "an axe", "axes" },
            { "a crown", "crowns" },
            { "a crescent", "crescents" },
            { "a sun in splendour", "suns in splendour" },
            { "a tower", "towers" },
            { "a ship", "ships" },
            { "an anvil", "anvils" },
            { "a wolf rampant", "wolves rampant" },
            { "a bear rampant", "bears rampant" },
            { "a horse rampant", "horses rampant" },
            { "a sabre cat rampant", "sabre cats rampant" },
            { "a mammoth rampant", "mammoths rampant" },
            { "an elk rampant", "elks rampant" },  // DHR-50
            { "a goat rampant", "goats rampant" },
            { "an eye irradiated", "eyes irradiated" },  // DHR-20, guild offices
            { "a battle-axe", "battle-axes" },
            { "a lozenge surmounting an annulet", "lozenges each surmounting an annulet" },
            { "a dexter hand appaumée", "dexter hands appaumée" },
            { "a cogwheel", "cogwheels" },  // DHR-20, sibling deeds
        };
        constexpr std::string_view kNumbers[] = { "", "one", "two", "three", "four", "five", "six", "seven", "eight" };
        static_assert(std::size(kCharges) == static_cast<std::size_t>(Charge::kCount));
        static_assert(std::size(kFields) == static_cast<std::size_t>(Division::kCount));

        std::string T(Tincture a_t) { return std::string(kTinctures[static_cast<int>(a_t)]); }
        // the line comes after the ordinary or division it shapes: "a fess wavy", "per pale embattled"
        std::string L(Line a_line) { return a_line == Line::Straight ? std::string() : " " + std::string(kLines[static_cast<int>(a_line)]); }
        std::string O(const Ordinary& a_o) { return std::string(kOrdinaries[static_cast<int>(a_o.type)]) + L(a_o.line) + " " + T(a_o.tincture); }

        // DHR-21: a charge's words, a whole beast's with its posture in place of "rampant": "a wolf sejant", "wolves sejant"
        std::pair<std::string, std::string> ChargeWords(Charge a_charge, Posture a_posture)
        {
            const auto& w = kCharges[static_cast<int>(a_charge)];
            std::string one(w.one), many(w.many);
            if (a_posture != Posture::Rampant)
                for (auto* s : { &one, &many })
                    if (const auto at = s->rfind(" rampant"); at != std::string::npos) s->replace(at + 1, std::string::npos, Name(a_posture));
            return { one, many };
        }

        // DHR-51: a pack's charge: its English name (pack.json's, else its file's), "a griffin" and "griffins"
        std::pair<std::string, std::string> PackWords(std::string_view a_id)
        {
            std::string words;
            if (const auto c = PackRegistry::Global().Find(a_id)) words = c->english;
            if (words.empty()) {
                words = std::string(a_id.substr(a_id.find('/') + 1));
                std::ranges::replace(words, '-', ' ');
            }
            const bool vowel = !words.empty() && std::string_view("aeiou").find(words[0]) != std::string_view::npos;
            return { std::string(vowel ? "an " : "a ") + words, words + "s" };
        }

        // "a wolf's head erased argent", "three towers in pale Or", "two swords erect counterchanged"
        std::string Charges(const ChargeGroup& g, bool a_laidOutByOrdinary)
        {
            // DHR-23: a drawn charge is "a device of my own": the blazon can't carry its drawing, the share code does
            const auto [one, many] = !g.drawn.empty() ? std::pair<std::string, std::string>{ "a device of my own", "devices of my own" }
                                     : g.pack.empty() ? ChargeWords(g.charge, g.posture) : PackWords(g.pack);
            const struct
            {
                const std::string &one, &many;
            } w{ one, many };
            auto colour = g.counterchanged ? std::string("counterchanged") : T(g.tincture);
            // DHR-18: "armed and langued gules", "armed Or and langued gules", "langued azure"
            if (g.armed && g.langued && *g.armed == *g.langued) colour += " armed and langued " + T(*g.armed);
            else {
                if (g.armed) colour += " armed " + T(*g.armed);
                if (g.langued) colour += std::string(g.armed ? " and" : "") + " langued " + T(*g.langued);
            }
            if (g.crowned) colour += " crowned " + T(*g.crowned);
            if (g.holding) {
                // "holding a sword argent", "holding swords argent": a held sword is slanted, so not "erect"
                const auto& item = kCharges[static_cast<int>(*g.holding)];
                std::string what(g.count == 1 ? item.one : item.many);
                if (const auto at = what.find(" erect"); at != std::string::npos) what.erase(at);
                colour += " holding " + what + " " + T(g.held);
            }
            // DHR-18: "semé of crowns Or", powdered over the field
            if (!a_laidOutByOrdinary && g.arrangement == Arrangement::Seme && g.place == Place::Field) return "semé of " + std::string(w.many) + " " + colour;
            if (g.count == 1) return std::string(w.one) + " " + colour;
            std::string text = std::string(kNumbers[g.count]) + " " + std::string(w.many);
            if (!a_laidOutByOrdinary) {
                if (g.arrangement == Arrangement::InPale) text += " in pale";
                else if (g.arrangement == Arrangement::InFess && g.place == Place::Field) text += " in fess";
                else if (g.arrangement == Arrangement::InBend) text += " in bend";
                else if (g.arrangement == Arrangement::InOrle) text += " in orle";
            }
            return text + " " + colour;
        }
    }

    std::string Blazon(const Arms& a)
    {
        // DHR-99: quarterly, each coat blazoned in its turn
        if (a.marshal != Marshal::None && a.quartered.size() == 1) {
            Arms first = a;
            first.marshal = Marshal::None;
            first.quartered.clear();
            first.cadency = Cadency::None;
            auto text = "Quarterly, 1 and 4: " + Blazon(first) + "; 2 and 3: " + Blazon(a.quartered[0]);
            // DHR-103: the mark is the whole shield's, named once at the end, in the tincture it has over both quarters
            constexpr std::string_view kMarks[] = { "", "a label of three points", "a crescent", "a mullet", "a martlet", "an annulet", "a fleur-de-lis", "a rose", "a cross moline", "an octofoil" };
            if (a.cadency != Cadency::None) text += ", over all " + std::string(kMarks[static_cast<int>(a.cadency)]) + " " + T(CadencyTincture(a)) + " for difference";
            return text;
        }
        std::string field(kFields[static_cast<int>(a.division)]);
        if (a.line != Line::Straight)
            if (const auto at = field.find(" {1}"); at != std::string::npos) field.insert(at, L(a.line));
        const auto  put = [&](std::string_view a_key, const std::string& a_value) {
            if (const auto at = field.find(a_key); at != std::string::npos) field.replace(at, a_key.size(), a_value);
        };
        put("{1}", T(a.tinctures[0]));
        put("{2}", T(a.tinctures[1]));
        if (!a.paint.empty()) field = "Hand-drawn arms";

        std::string text = field;
        const auto* main = a.Main();
        const auto* group = a.Group(Place::Field);
        if (main && group) text += ", " + O(*main) + " between " + Charges(*group, true);
        else if (main) text += ", " + O(*main);
        else if (group) text += ", " + Charges(*group, false);

        // the bordure, then the chief: what is named later lies over what came before, and the chief surmounts the
        // bordure (DHR-44)
        if (const auto* bordure = a.Find(OrdinaryType::Bordure)) text += ", " + O(*bordure);
        // DHR-17: the canton lies over the bordure and under a chief
        if (const auto* canton = a.Find(OrdinaryType::Canton)) text += ", " + O(*canton);
        // DHR-20: a Thane's canton, where a canton lies, named with its hold ("a canton per bend Or and Vert for Whiterun")
        if (a.thane) {
            const auto  design = CantonOf(*a.thane);
            std::string phrase(kFields[static_cast<int>(design.division)]);
            if (const auto at = phrase.find("{1}"); at != std::string::npos) phrase.replace(at, 3, T(design.tinctures[0]));
            if (const auto at = phrase.find("{2}"); at != std::string::npos) phrase.replace(at, 3, T(design.tinctures[1]));
            text += ", a canton " + phrase + " for " + std::string(HoldName(*a.thane));
        }
        // DHR-20, augmentations: a canton of honour
        if (a.augmentation == Augmentation::Dragon) text += ", a canton gules charged with a dragon displayed Or";
        if (a.augmentation == Augmentation::DragonHead) text += ", a canton gules charged with a dragon's head erased Or";
        if (const auto* chief = a.Find(OrdinaryType::Chief)) {
            if (const auto* top = a.Group(Place::OnChief)) text += ", on a chief" + L(chief->line) + " " + T(chief->tincture) + " " + Charges(*top, true);
            else text += ", " + O(*chief);
        }
        // DHR-41: a mark of cadency, named last as heraldry does
        constexpr std::string_view kMarks[] = { "", "a label of three points", "a crescent", "a mullet", "a martlet", "an annulet", "a fleur-de-lis", "a rose", "a cross moline", "an octofoil" };
        if (a.cadency != Cadency::None) text += ", " + std::string(kMarks[static_cast<int>(a.cadency)]) + " " + T(CadencyTincture(a)) + " for difference";

        if (!text.empty() && text[0] >= 'a' && text[0] <= 'z') text[0] = static_cast<char>(text[0] - 32);
        return text;
    }
    // ---- the parser (DHR-19, docs/DESIGN.md §7) ----------------------------------------------------------------------
    // The writer's grammar read back, word by word, over the same tables. It also takes plain colour names ("gold",
    // "silver", "red"), "an" or "one" for "a", "seme" for "semé", and commas or none.
    namespace
    {
        struct Token
        {
            std::string w;        // lower case
            std::size_t at, len;  // in characters (code points), as the page counts them
        };

        bool Separator(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == ',' || c == ';' || c == ':' || c == '.'; }

        std::vector<Token> Tokens(std::string_view a_text)
        {
            std::vector<Token> out;
            std::size_t        chars = 0;
            Token              cur{ {}, 0, 0 };
            const auto         flush = [&] {
                if (cur.w.empty()) return;
                // the curly apostrophe as the straight one, "seme" as "semé"
                for (std::size_t p; (p = cur.w.find("\xE2\x80\x99")) != std::string::npos;) cur.w.replace(p, 3, "'");
                if (cur.w == "seme") cur.w = "sem\xC3\xA9";
                out.push_back(cur);
                cur = { {}, 0, 0 };
            };
            for (std::size_t i = 0; i < a_text.size(); ++i) {
                const char c = a_text[i];
                const bool lead = (static_cast<unsigned char>(c) & 0xC0) != 0x80;  // the first byte of a character
                if (Separator(c)) flush();
                else {
                    if (cur.w.empty()) cur.at = chars;
                    cur.w += (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
                    if (lead) ++cur.len;
                }
                if (lead) ++chars;
            }
            flush();
            return out;
        }

        std::vector<std::string> Words(std::string_view a_phrase)
        {
            std::vector<std::string> out;
            for (const auto& t : Tokens(a_phrase)) out.push_back(t.w);
            return out;
        }

        class Parser
        {
        public:
            explicit Parser(std::vector<Token> a_tokens) : _t(std::move(a_tokens)) {}

            BlazonParse Run(Shape a_shape)
            {
                Arms a;
                a.shape = a_shape;
                if (!Field(a)) return Fail();
                while (!Done())
                    if (!Item(a)) return Fail();
                if (!Structure(a).empty()) return FailAt(_lastItem);
                // stored as a roll stores them: the main ordinary, the chief, the bordure, then the canton; the field's charges first
                const auto rank = [](const Ordinary& o) { return IsMain(o.type) ? 0 : o.type == OrdinaryType::Chief ? 1 : o.type == OrdinaryType::Bordure ? 2 : 3; };
                std::ranges::stable_sort(a.ordinaries, {}, rank);
                std::ranges::stable_sort(a.groups, {}, [](const ChargeGroup& g) { return g.place == Place::OnChief; });
                Normalise(a);
                return { a, 0, 0 };
            }

        private:
            std::vector<Token> _t;
            std::size_t        _i = 0, _lastItem = 0;

            bool Done() const { return _i >= _t.size(); }

            BlazonParse Fail() const { return FailAt(_i); }
            BlazonParse FailAt(std::size_t a_token) const
            {
                if (a_token < _t.size()) return { std::nullopt, _t[a_token].at, _t[a_token].len };
                // the blazon stops short: the place just after its last word
                const auto end = _t.empty() ? 0 : _t.back().at + _t.back().len;
                return { std::nullopt, end, 0 };
            }

            // the phrase's words next, then past them
            bool Eat(std::string_view a_phrase)
            {
                const auto w = Words(a_phrase);
                if (w.empty() || _i + w.size() > _t.size()) return false;
                for (std::size_t k = 0; k < w.size(); ++k)
                    if (_t[_i + k].w != w[k]) return false;
                _i += w.size();
                return true;
            }

            // the longest of a table's phrases next: its index, and past it
            std::optional<std::size_t> Longest(std::span<const std::string_view> a_table, std::string_view a_drop = {})
            {
                std::optional<std::size_t> best;
                std::size_t                bestLen = 0;
                for (std::size_t n = 0; n < a_table.size(); ++n) {
                    std::string_view phrase = a_table[n];
                    if (!a_drop.empty())
                        if (const auto at = phrase.find(a_drop); at != std::string_view::npos) phrase = phrase.substr(0, at);
                    const auto start = _i;
                    if (Eat(phrase) && _i - start > bestLen) best = n, bestLen = _i - start;
                    _i = start;
                }
                if (best) _i += bestLen;
                return best;
            }

            std::optional<Tincture> Tinct()
            {
                if (Done()) return std::nullopt;
                static constexpr std::pair<std::string_view, Tincture> kPlain[] = { { "gold", Tincture::Or }, { "yellow", Tincture::Or }, { "silver", Tincture::Argent },
                    { "white", Tincture::Argent }, { "red", Tincture::Gules }, { "blue", Tincture::Azure }, { "green", Tincture::Vert }, { "black", Tincture::Sable },
                    { "purple", Tincture::Purpure } };
                for (const auto& [word, t] : kPlain)
                    if (_t[_i].w == word) return ++_i, t;
                if (const auto n = Longest(kTinctures)) return static_cast<Tincture>(*n);
                return std::nullopt;
            }

            Line LineOpt()
            {
                if (Done()) return Line::Straight;
                for (std::size_t n = 1; n < std::size(kLines); ++n)
                    if (_t[_i].w == kLines[n]) return ++_i, static_cast<Line>(n);
                return Line::Straight;
            }

            bool Field(Arms& a)
            {
                // a divided field: "per pale [wavy] gules and Or"; "paly of six" may be just "paly"
                auto d = Longest(kFields, " {1}");
                if (!d) d = Longest(kFields, " of six");
                if (d && *d != 0) {
                    a.division = static_cast<Division>(*d);
                    Eat("of six");
                    a.line = LineOpt();
                    const auto t0 = Tinct();
                    if (!t0) return false;
                    if (!Eat("and")) return false;
                    const auto t1 = Tinct();
                    if (!t1) return false;
                    a.tinctures = { *t0, *t1 };
                    return true;
                }
                const auto t = Tinct();
                if (!t) return false;
                a.division = Division::Plain;
                a.tinctures[0] = *t;
                return true;
            }

            bool Item(Arms& a)
            {
                _lastItem = _i;
                // "a crescent Or for difference": a mark of cadency, its tincture the writer's own
                {
                    const auto start = _i;
                    static constexpr std::string_view kMarks[] = { "", "a label of three points", "a crescent", "a mullet", "a martlet", "an annulet", "a fleur-de-lis", "a rose", "a cross moline", "an octofoil" };
                    if (const auto m = Longest(kMarks); m && *m != 0 && Tinct() && Eat("for difference")) {
                        if (a.cadency != Cadency::None) return _i = start, false;
                        a.cadency = static_cast<Cadency>(*m);
                        return true;
                    }
                    _i = start;
                }
                // DHR-20: "a canton per bend Or and Vert for Whiterun", a Thane's canton: its design must be that hold's
                {
                    const auto start = _i;
                    Arms       design;
                    // DHR-20, augmentations: "a canton gules charged with a dragon displayed Or"
                    if (Eat("a canton")) {
                        const auto after = _i;
                        if (Tinct() == Tincture::Gules) {
                            // the whole dragon, or its head (one word, "dragon's", to the tokens)
                            const auto kind = Eat("charged with a dragon displayed")        ? std::optional(Augmentation::Dragon)
                                              : Eat("charged with a dragon's head erased") ? std::optional(Augmentation::DragonHead)
                                                                                             : std::nullopt;
                            if (kind && Tinct() == Tincture::Or) {
                                if (a.augmentation) return _i = start, false;
                                a.augmentation = *kind;
                                return true;
                            }
                        }
                        _i = after;
                    }
                    _i = start;
                    if (Eat("a canton") && !Done() && _t[_i].w != "or" && Field(design) && design.division != Division::Plain && Eat("for")) {
                        for (int h = 0; h < static_cast<int>(Hold::kCount); ++h) {
                            const auto hold = static_cast<Hold>(h);
                            const auto here = _i;
                            if (!Eat(HoldName(hold))) continue;
                            const auto want = CantonOf(hold);
                            if (a.thane || want.division != design.division || want.tinctures != design.tinctures || design.line != Line::Straight)
                                return _i = here, false;
                            a.thane = hold;
                            return true;
                        }
                    }
                    _i = start;
                }
                if (Eat("on a chief")) {
                    if (a.Find(OrdinaryType::Chief)) return _i = _lastItem, false;
                    Ordinary chief{ OrdinaryType::Chief, Tincture::Argent, LineOpt() };
                    const auto t = Tinct();
                    if (!t) return false;
                    chief.tincture = *t;
                    a.ordinaries.push_back(chief);
                    return Group(a, Place::OnChief);
                }
                if (const auto o = Longest(kOrdinaries)) {
                    const auto type = static_cast<OrdinaryType>(*o);
                    if (a.Find(type) || (IsMain(type) && a.Main()) || a.ordinaries.size() >= Arms::kMaxOrdinaries) return _i = _lastItem, false;
                    Ordinary ordinary{ type, Tincture::Argent, LineOpt() };
                    const auto t = Tinct();
                    if (!t) return false;
                    ordinary.tincture = *t;
                    a.ordinaries.push_back(ordinary);
                    if (IsMain(type) && Eat("between")) return Group(a, Place::Field);
                    return true;
                }
                return Group(a, Place::Field);
            }

            bool Group(Arms& a, Place a_place)
            {
                const auto start = _i;
                if (a.Group(a_place)) return false;
                ChargeGroup g;
                g.place = a_place;
                std::optional<Charge> charge;
                bool                  seme = false;
                if (Eat("sem\xC3\xA9 of")) {
                    seme = true;
                    if (const auto c = Longest(Many())) Pick(*c, charge, g.posture);
                } else if (Eat("a") || Eat("an") || Eat("one")) {
                    g.count = 1;
                    if (const auto c = Longest(One())) Pick(*c, charge, g.posture);
                } else {
                    for (int n = 2; n <= 8 && !Done(); ++n)
                        if (_t[_i].w == kNumbers[n]) {
                            ++_i;
                            g.count = n;
                            if (const auto c = Longest(Many())) Pick(*c, charge, g.posture);
                            break;
                        }
                }
                // DHR-51: else a pack's charge, by the words its blazon gives it
                if (!charge) {
                    std::size_t                       best = 0;
                    std::shared_ptr<const PackCharge> found;
                    const auto                        start2 = _i;
                    for (const auto& c : PackRegistry::Global().All()) {
                        const auto [one, many] = PackWords(c->Id());
                        const std::string_view phrase = g.count == 1 ? std::string_view(one).substr(one.find(' ') + 1) : std::string_view(many);
                        _i = start2;
                        if (Eat(phrase) && _i - start2 > best) best = _i - start2, found = c;
                    }
                    _i = start2 + best;
                    if (!found) return false;
                    g.pack = found->Id();
                    charge = Charge::Tower;
                }
                g.charge = *charge;

                // the arrangement, when the charges lie on the field by themselves
                std::optional<Arrangement> said;
                static constexpr std::pair<std::string_view, Arrangement> kSaid[] = { { "in pale", Arrangement::InPale }, { "in fess", Arrangement::InFess },
                                                                                       { "in bend", Arrangement::InBend }, { "in orle", Arrangement::InOrle } };
                for (const auto& [phrase, arrangement] : kSaid)
                    if (Eat(phrase)) {
                        said = arrangement;
                        break;
                    }
                const auto* main = a.Main();
                if (seme) g.arrangement = Arrangement::Seme;
                else if (said) g.arrangement = *said;
                else g.arrangement = g.count == 1 ? Arrangement::Single : g.count == 2 ? Arrangement::Two : Arrangement::ThreeTwoAndOne;
                // as many as the arrangement (or the ordinary they lie round, or the chief) holds
                const bool fits = a_place == Place::OnChief ? (g.count == 1 || g.count == 3) && !said && !seme
                                  : main                    ? g.count == CountAround(main->type) && !said && !seme
                                                            : g.count == CountOf(g.arrangement);
                if (!fits) return _i = start, false;
                if (a_place == Place::OnChief) g.arrangement = g.count == 3 ? Arrangement::InFess : Arrangement::Single;

                if (Eat("counterchanged")) g.counterchanged = true;
                else {
                    const auto t = Tinct();
                    if (!t) return false;
                    g.tincture = *t;
                }
                // armed and langued, crowned, holding (DHR-18)
                for (bool more = true; more && !Done();) {
                    more = false;
                    if (Eat("armed and langued")) {
                        const auto t = Tinct();
                        if (!t) return false;
                        g.armed = g.langued = *t;
                        more = true;
                    } else if (Eat("armed")) {
                        const auto t = Tinct();
                        if (!t) return false;
                        g.armed = *t;
                        more = true;
                    } else if (Eat("and langued") || Eat("langued")) {
                        const auto t = Tinct();
                        if (!t) return false;
                        g.langued = *t;
                        more = true;
                    } else if (Eat("crowned")) {
                        const auto t = Tinct();
                        if (!t) return false;
                        g.crowned = *t;
                        more = true;
                    } else if (Eat("holding")) {
                        const auto before = _i;
                        if (Eat("a sword") || Eat("swords")) g.holding = Charge::Sword;
                        else if (Eat("an axe") || Eat("axes")) g.holding = Charge::Axe;
                        else return false;
                        Eat("erect");
                        const auto t = Tinct();
                        if (!t) return _i = before, false;
                        g.held = *t;
                        more = true;
                    }
                }
                // DHR-89: a pack's charge by its own drawing, which may have claws and teeth or a tongue
                if (!g.pack.empty()) {
                    const auto pack = PackRegistry::Global().Find(g.pack);
                    if ((g.armed && !(pack && pack->armed)) || (g.langued && !(pack && pack->langued))) return _i = start, false;
                } else if ((g.armed || g.langued) && !CanBeArmed(g.charge)) {
                    return _i = start, false;
                }
                if ((g.crowned || g.holding) && !CanBeCrowned(g.charge)) return _i = start, false;
                a.groups.push_back(g);
                return true;
            }

            // the charges' words without their article ("tower", "wolf's head erased"), and in the plural
            // Every charge's words by its place in Charge, then (DHR-21) the whole beasts in their other postures, each
            // with its charge and posture
            struct Phrases
            {
                std::vector<std::string>                   one, many;
                std::vector<std::string_view>              oneViews, manyViews;
                std::vector<std::pair<Charge, Posture>>    picks;
            };
            static const Phrases& Table()
            {
                static const Phrases table = [] {
                    Phrases t;
                    const auto add = [&](Charge a_c, Posture a_p) {
                        const auto [one, many] = ChargeWords(a_c, a_p);
                        t.one.push_back(one.substr(one.find(' ') + 1));
                        t.many.push_back(many);
                        t.picks.emplace_back(a_c, a_p);
                    };
                    for (int n = 0; n < static_cast<int>(Charge::kCount); ++n) add(static_cast<Charge>(n), Posture::Rampant);
                    for (int n = 0; n < static_cast<int>(Charge::kCount); ++n)
                        for (int p = 1; p < static_cast<int>(Posture::kCount); ++p)
                            if (HasPosture(static_cast<Charge>(n), static_cast<Posture>(p))) add(static_cast<Charge>(n), static_cast<Posture>(p));
                    for (std::size_t n = 0; n < t.one.size(); ++n) {
                        t.oneViews.push_back(t.one[n]);
                        t.manyViews.push_back(t.many[n]);
                    }
                    return t;
                }();
                return table;
            }
            static std::span<const std::string_view> One() { return Table().oneViews; }
            static std::span<const std::string_view> Many() { return Table().manyViews; }
            static void Pick(std::size_t a_n, std::optional<Charge>& a_charge, Posture& a_posture)
            {
                a_charge = Table().picks[a_n].first;
                a_posture = Table().picks[a_n].second;
            }
        };
    }

    BlazonParse ParseBlazon(std::string_view a_text, Shape a_shape)
    {
        if (a_text.size() > kMaxBlazon) return { std::nullopt, 0, 0 };
        return Parser(Tokens(a_text)).Run(a_shape);
    }
}
