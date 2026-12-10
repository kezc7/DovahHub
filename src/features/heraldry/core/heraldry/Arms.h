#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Json.h"

// The arms model (docs/DESIGN.md §4): one shield, a field, up to three ordinaries and up to two charge groups, with
// lines of partition and the two furs (DHR-33). Everything else (SVG, blazon, share code) is made from this.
namespace dovah::heraldry
{
    // Each list's order is part of the share code format (ShareCode.h): append only, never reorder or remove.
    enum class Shape : std::uint8_t { Heater, Kite, Round, Imperial, Banner, kCount };
    enum class Division : std::uint8_t { Plain, PerPale, PerFess, PerBend, PerBendSinister, Quarterly, PerChevron, Gyronny, Paly, Barry, Chequy,
                                         PerSaltire, Bendy, BendySinister, kCount };  // DHR-17: the last three
    // The seven metals and colours, then the furs (DHR-33). Rolls, seeds and banner layers use only the first seven.
    enum class Tincture : std::uint8_t { Or, Argent, Gules, Azure, Vert, Sable, Purpure, Ermine, Vair, Potent, kCount };  // potent: DHR-17
    inline constexpr int kBaseTinctures = 7;
    // DHR-17: the pile and the pall are main ordinaries (charges are laid out round them); the canton, like the chief and
    // the bordure, is not
    enum class OrdinaryType : std::uint8_t { Chief, Fess, Pale, Bend, Chevron, Cross, Saltire, Bordure, Canton, Pile, Pall, Bars, Chevronels, Bendlets, kCount };
    // (the last three are pairs of the diminutives: two bars, two chevronels, two bendlets; main ordinaries too)
    // DHR-50: Elk and Goat are whole beasts made only from shared limbs; rolls never draw them (Generator.cpp)
    // DHR-20, guild offices: Eye (irradiated), BattleAxe, Lozenge (over an annulet) and Hand (appaumée), each opened by
    // heading a guild; rolls never draw them either. Until 0.4.28 they were a book, a bugle-horn, a purse and a dagger,
    // in the same places, so arms bearing one of those now bear its office's new charge
    enum class Charge : std::uint8_t { Dragon, Wolf, Bear, Horse, Hawk, SabreCat, Mammoth, Tree, Sword, Axe, Crown, Moon, Sun, Tower, Ship, Anvil, WolfRampant, BearRampant, HorseRampant, SabreCatRampant, MammothRampant, Elk, Goat,
                                       Eye, BattleAxe, Lozenge, Hand, Cogwheel, kCount };  // DHR-20, sibling deeds: the cogwheel
    // The line a division or an ordinary's edge is drawn with (DHR-33)
    enum class Line : std::uint8_t { Straight, Wavy, Embattled, Indented, Engrailed, Invected, Dancetty, Nebuly, Raguly, Dovetailed, kCount };  // the last two: DHR-17
    // Where a charge group sits. Field: on the field, laid out by the main ordinary (between it) or, with none, by
    // the arrangement. OnChief: on the chief, in a row.
    enum class Place : std::uint8_t { Field, OnChief, kCount };
    // How a field group with no main ordinary is laid out (docs/DESIGN.md §4, first release).
    enum class Arrangement : std::uint8_t { Single, Two, ThreeTwoAndOne, InPale, InFess, InBend, InOrle, Seme, kCount };  // the last three: DHR-18
    // DHR-41: a mark of cadency (DESIGN.md §10), set small at the top of the shield in a tincture that reads on it
    // DHR-21: the rest of the nine marks a family's children bear by birth order. Appended only: the share code and the
    // co-save keep a mark by its place here.
    enum class Cadency : std::uint8_t { None, Label, Crescent, Mullet, Martlet, Annulet, FleurDeLis, Rose, CrossMoline, Octofoil, kCount };
    // DHR-41: how a follower's arms differ from the player's, when they bear the player's arms: a bordure (or a
    // different one) or a mark of cadency
    enum class Difference : std::uint8_t { None, Bordure, Label, Crescent, Mullet, kCount };
    // DHR-21: how a whole beast (the "rampant" charges) stands. Rampant is the hand-drawn one; the others are built from
    // shared limbs. Appended only: the share code keeps a posture by its place here.
    enum class Posture : std::uint8_t { Rampant, Passant, Statant, Sejant, Couchant, kCount };
    // DHR-50: the full achievement round the shield. The helm by rank: Auto is iron until the rank is known (a Thane's
    // gold later); None leaves the helm, and its mantling, off. Supporters stand either side, rampant, holding the
    // shield. Appended only: share codes keep each by its place here.
    enum class Helm : std::uint8_t { Auto, None, Iron, Gold, kCount };
    enum class Supporters : std::uint8_t { None, SabreCats, Wolves, Bears, Horses, HorseAndWolf, kCount };
    // DHR-20, thanes: the nine holds, for a Thane's canton (an augmentation of honour). Appended only: share codes and
    // the earned record keep each by its place here.
    enum class Hold : std::uint8_t { Haafingar, Reach, Whiterun, Eastmarch, Rift, Pale, Falkreath, Hjaalmarch, Winterhold, kCount };
    // DHR-20, augmentations: a canton of honour for a deed. Dragon: a canton gules charged with a dragon displayed Or,
    // for the first dragon soul. Appended only: share codes keep each by its place here.
    enum class Augmentation : std::uint8_t { Dragon, DragonHead, kCount };  // the second: the same canton with a dragon's head
    // DHR-99: arms marshalled with another coat, quarterly: the arms in the first and fourth quarters, the other coat in
    // the second and third. QuarterlySpouse: the spouse's, kept in step as theirs change; QuarterlyCopy: as chosen (from
    // a saved design). Appended only: share codes keep it by its place here.
    enum class Marshal : std::uint8_t { None, QuarterlySpouse, QuarterlyCopy, kCount };

    std::string_view Name(Shape);
    std::string_view Name(Division);
    std::string_view Name(Tincture);
    std::string_view Name(OrdinaryType);
    std::string_view Name(Charge);
    std::string_view Name(Place);
    std::string_view Name(Arrangement);
    std::string_view Name(Line);
    std::string_view Name(Cadency);
    std::string_view Name(Difference);
    std::string_view Name(Posture);
    std::string_view Name(Helm);
    std::string_view Name(Supporters);
    std::string_view Name(Hold);
    std::string_view Name(Augmentation);
    std::string_view Name(Marshal);  // "none", "quarterlySpouse", "quarterlyCopy"

    template <class E>
    std::optional<E> FromName(std::string_view a_name);

    bool IsMetal(Tincture a_t);
    bool IsFur(Tincture a_t);  // ermine, vair: neither metal nor colour, so they go with either (but not with themselves)
    // Two tinctures break the rule of tincture together: the same one, or both metals, or both colours.
    bool Clash(Tincture a, Tincture b);
    // Lines go on the divisions with straight partitions (per pale, fess, bend, bend sinister, quarterly, chevron, paly,
    // barry) and on every ordinary but the bordure.
    bool TakesLine(Division a_d);
    bool TakesLine(OrdinaryType a_o);
    bool IsMultiPart(Division a_d);  // gyronny, paly, barry, chequy
    // fess, pale, bend, chevron, cross, saltire: the one ordinary a field group is laid out around
    bool IsMain(OrdinaryType a_o);

    struct Ordinary
    {
        OrdinaryType type = OrdinaryType::Chief;
        Tincture     tincture = Tincture::Or;
        Line         line = Line::Straight;
        bool         operator==(const Ordinary&) const = default;
    };

    // DHR-40: a charge placed by hand, as a nudge from the place its arrangement gives it: dx, dy in shield units, size
    // in percent of its own. The blazon is the same either way: where exactly a charge sits is the artist's, not the
    // blazon's.
    struct Placed
    {
        static constexpr int kMaxShift = 120, kMinSize = 25, kMaxSize = 250;
        int                  dx = 0, dy = 0, size = 100;
        bool                 operator==(const Placed&) const = default;
    };

    struct ChargeGroup
    {
        Charge      charge = Charge::Wolf;
        Tincture    tincture = Tincture::Argent;
        bool        counterchanged = false;  // the other tincture on each side of a divided field; tincture unused
        int         count = 1;
        Arrangement arrangement = Arrangement::Single;
        Place       place = Place::Field;
        std::vector<Placed> placed;  // DHR-40: one per charge, in the arrangement's order, or none (all where it puts them)
        // DHR-18: claws and teeth, and the tongue, in a tincture of their own (none: as the charge). Beasts only.
        std::optional<Tincture> armed, langued;
        std::optional<Tincture> crowned;  // a crown on the head
        std::optional<Charge>   holding;  // a sword or an axe in the lower forepaw, in the tincture held
        Tincture                held = Tincture::Or;
        Posture                 posture = Posture::Rampant;  // DHR-21: a whole beast's posture
        // DHR-51: a charge from a pack, "pack/name" (charge is then Tower, and unused); "" for a built-in charge
        std::string             pack;
        // DHR-23: a charge drawn by the player, 128 bytes of a 32 x 32 grid (Drawn.h; charge is then Tower, and unused);
        // empty for any other charge
        std::vector<std::uint8_t> drawn;
        bool        operator==(const ChargeGroup&) const = default;
    };

    // DHR-50: what is drawn round the shield. The motto is the player's words, drawn by the page on the scroll, never in
    // the drawing; kept to kMaxMotto bytes of UTF-8, with no control characters.
    struct Achievement
    {
        static constexpr std::size_t kMaxMotto = 40;
        Helm                         helm = Helm::Auto;
        std::optional<Charge>        crest;  // on a torse on the helm
        Tincture                     crestTincture = Tincture::Or;
        Supporters                   supporters = Supporters::None;
        std::string                  motto;
        bool                         operator==(const Achievement&) const = default;
        bool                         Default() const { return *this == Achievement{}; }
    };

    struct Arms
    {
        static constexpr int kVersion = 1;
        static constexpr std::size_t kMaxOrdinaries = 4;  // a main one, a chief, a bordure and a canton (DHR-17)
        static constexpr std::size_t kMaxGroups = 2;

        Shape                    shape = Shape::Heater;
        Division                 division = Division::Plain;
        std::array<Tincture, 2>  tinctures{ Tincture::Azure, Tincture::Argent };  // the second only when divided
        Line                     line = Line::Straight;                          // the division's line
        std::vector<Ordinary>    ordinaries;
        std::vector<ChargeGroup> groups;
        Cadency                  cadency = Cadency::None;  // DHR-41
        Achievement              achievement;              // DHR-50
        std::optional<Hold>      thane;                    // DHR-20: a Thane's canton, in the dexter chief
        std::optional<Augmentation> augmentation;          // DHR-20: a canton of honour, in the same place
        std::vector<std::uint8_t> paint;                    // Drawn.h: full-shield artwork, over the plain field
        // DHR-99: marshalled: the other coat, alone in this list, in the second and third quarters. Never itself
        // marshalled or painted; painted arms are never marshalled. Empty when marshal is None.
        Marshal                  marshal = Marshal::None;
        std::vector<Arms>        quartered;

        bool operator==(const Arms&) const = default;

        const Ordinary*    Find(OrdinaryType a_type) const;
        const Ordinary*    Main() const;  // the main ordinary, if any
        const ChargeGroup* Group(Place a_place) const;
    };

    // How many charges a field group has around a main ordinary: fess 3, pale 2, bend 2, chevron 3, cross 4, saltire 4.
    int CountAround(OrdinaryType a_main);
    // DHR-18: the charges drawn with claws and teeth, and with a tongue, that can take a tincture of their own
    bool CanBeArmed(Charge a_charge);
    bool CanBeLangued(Charge a_charge);
    bool CanBeCrowned(Charge a_charge);
    bool CanHold(Charge a_beast, Charge a_item);  // a rampant beast holds a sword or an axe
    // DHR-21: whether this charge can stand so: the whole beasts in any posture, except where another charge is that
    // beast so already (the bear passant, the mammoth statant), so a blazon always reads back as it was
    bool HasPosture(Charge a_charge, Posture a_posture);
    // DHR-51: a pack charge's id as arms keep it ("pack/name", both slugs), or "" for anything else
    std::string PackIdOf(std::string_view a_text);
    // The count each arrangement means: single 1, two 2, three (two and one) 3, in pale 3, in fess 3.
    int CountOf(Arrangement a_arrangement);
    // the most charges a group may hold in this arrangement: eight in orle, four otherwise (DHR-18)
    int MaxCount(Arrangement a_arrangement);

    // ---- structure ----------------------------------------------------------------------------------------------------
    // What makes arms well-formed, apart from colours: at most one of each ordinary and at most one main ordinary;
    // a group on the chief needs a chief; a field group's count fits its layout; at most one group per place.
    // Empty when the arms are well-formed. Codes: "ordinaries", "duplicate-ordinary", "two-main-ordinaries", "groups",
    // "duplicate-place", "on-chief-without-chief", "count", "counterchanged-on-plain", "drawn" (a drawing that isn't 128
    // bytes with a cell in it, or one with a pack's charge too, DHR-23), "two-cantons" (a Thane's canton
    // and a canton both, or either with a canton of honour, DHR-20).
    std::vector<std::string> Structure(const Arms& a_arms);

    // ---- the rule of tincture ------------------------------------------------------------------------------------------
    // Never metal on metal or colour on colour:
    //   a divided field is one metal and one colour;
    //   an ordinary on a plain field is the other class; on a divided field it is neither of the field's tinctures;
    //   a field group follows the same two rules (or is counterchanged on a divided field);
    //   a group on the chief is the other class from the chief;
    //   a bordure differs from a chief it meets.
    // Empty when the arms follow the rule. Codes: "field-same-class", "ordinary-on-field:<type>", "charges-on-field",
    // "charges-on-chief", "bordure-on-chief".
    std::vector<std::string> Problems(const Arms& a_arms);

    inline bool Follows(const Arms& a_arms) { return Structure(a_arms).empty() && Problems(a_arms).empty(); }

    // Sets the values nothing reads to fixed ones, so equal arms compare equal: a line where none can go (a plain,
    // gyronny or chequy field, a bordure) straight again, a plain field's second tincture, a
    // counterchanged group's tincture, a field group's arrangement when a main ordinary lays it out, and a group on
    // the chief's arrangement (in fess when three, else single), and placements that don't match the count (or move
    // nothing) dropped, the rest clamped. FromJson, the generator and share codes all apply it.
    void Normalise(Arms& a_arms);
    // DHR-50: a motto as the arms keep it: no control characters, trimmed, at most Achievement::kMaxMotto bytes
    std::string CleanMotto(std::string_view a_text);

    // ---- a Thane's canton (DHR-20) ----------------------------------------------------------------------------------------
    // Each hold's canton is a design of its own: a partition in a metal and a colour, with no charge, so none reads as
    // the game's hold banners (docs/DESIGN.md §15: colours alone are safe). Each partition is used by one hold only.
    struct ThaneCanton
    {
        Division                division;  // per pale, per fess, per bend, per bend sinister, quarterly, per chevron,
                                           // per saltire, gyronny or chequy
        std::array<Tincture, 2> tinctures;
    };
    ThaneCanton CantonOf(Hold a_hold);
    // the hold's name as the blazon says it ("Whiterun", "the Reach")
    std::string_view HoldName(Hold a_hold);
    // the hold's name as a label on its own, the Herald tab's and Your Story's ("Whiterun", "The Reach"): the catalogue key
    std::string_view HoldLabel(Hold a_hold);

    // ---- cadency and differences (DHR-41) ----------------------------------------------------------------------------------
    // The tincture a mark of cadency is drawn in: argent, else gules, else Or, whichever doesn't clash with the chief
    // (or, without one, the field's first tincture) it lies on.
    Tincture CadencyTincture(const Arms& a_arms);
    // The player's arms as a follower bears them: with a bordure (or, when they have one, the bordure in another
    // tincture, never one that breaks the rule on the field or matches the chief), or with a mark of cadency.
    Arms Differenced(const Arms& a_arms, Difference a_difference);

    // ---- children (DHR-21, DESIGN.md §10) --------------------------------------------------------------------------------
    // The mark a child bears by birth order, from 1: label, crescent, mullet, martlet, annulet, fleur-de-lis, rose, cross
    // moline, octofoil. Past the ninth, the octofoil again; 0 or less, none.
    Cadency BirthMark(int a_order);
    // A child's arms: the family's (the player's) with their birth mark in place of any mark those bear. Derived, never
    // stored, unless the player edits that child's arms.
    Arms ChildArms(const Arms& a_family, int a_order);

    // ---- JSON (docs/DESIGN.md §4) ------------------------------------------------------------------------------------------
    //   {"v":1,"shape":"heater","field":{"division":"perPale","line":"straight","tinctures":["azure","or"]},
    //    "ordinaries":[{"type":"bordure","line":"straight","tincture":"argent"}],
    //    "charges":[{"id":"wolf","tincture":"argent","count":1,"arrangement":"single","place":"field"}]}
    // A counterchanged group has "counterchanged":true and no tincture. A group placed by hand (DHR-40) has
    // "placed":[{"x":dx,"y":dy,"size":percent}, ...], one per charge. A mark of cadency is "cadency":"label" (DHR-41).
    // A Thane's canton is "thane":"whiterun", a canton of honour "augmentation":"dragon" (DHR-20).
    json::Value ToJson(const Arms& a_arms);
    // nullopt (and a reason) for anything unknown or malformed; unknown extra keys are ignored. Validation runs on
    // every write, so a spec that fails Structure() is refused here too.
    std::optional<Arms> FromJson(const json::Value& a_json, std::string* a_why = nullptr);
    std::optional<Arms> FromJson(std::string_view a_text, std::string* a_why = nullptr);
}
