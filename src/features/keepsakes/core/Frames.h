#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Poster.h"
#include "core/texture/Image.h"

// Framed keepsakes (DKS-62 to DKS-64): portraits of the people closest to the player, inked from DovahHub's picture of
// them; charters that come with the Jarl's or the steward's letter when the player becomes a Thane or buys a home; and
// writing boxes, a desk wherever the player sets one down. Pure: drawing and records; the plugin reads the game, places
// and dresses them, and kept them in the co-save (record FRMS).
namespace keepsakes::frames
{
    // ---- portraits (DKS-62) --------------------------------------------------------------------------------------
    inline constexpr int          kPortraitWidth = 512, kPortraitHeight = 640;  // the frame's 24 x 32 face, 16 to the unit
    inline constexpr int          kInk = 256;                                    // the likeness kept, square, its ink in alpha
    inline constexpr std::int32_t kPortraitCost = 100;                           // gold, to the painter
    inline constexpr std::size_t  kMostPortraits = 16;
    inline constexpr double       kPaintingDays = 1.0;                           // ready a game day after it was ordered

    struct PortraitSpec
    {
        std::string   name;               // whose, as the player knows them
        std::string   language = "en";
        std::uint32_t seed = 1;           // the parchment's
    };

    // the portrait's face: parchment, the likeness inked large and framed by a ruled border, the name beneath
    texture::Image DrawPortrait(const PortraitSpec& a_spec, const poster::Fonts& a_fonts, const texture::Image& a_ink);
    std::string    DescribePortrait(const PortraitSpec& a_spec, std::string_view a_inkHash);

    // why a portrait of someone can't be ordered now (a catalogue key), "" when it can
    std::string_view CannotCommission(std::int32_t a_gold, std::size_t a_portraits, bool a_hasPicture, bool a_already);

    // ---- charters (DKS-63) ---------------------------------------------------------------------------------------
    inline constexpr int kCharterWidth = 512, kCharterHeight = 652;  // the frame's 40 x 52 face

    enum class CharterKind : std::uint8_t
    {
        Thane = 1,  // Thane of a hold: the Jarl's
        Deed = 2,   // a home bought: the steward's
    };

    struct CharterSpec
    {
        CharterKind   kind = CharterKind::Thane;
        std::string   hold;     // the hold's name, as the player reads it ("Whiterun", "the Rift")
        std::string   home;     // a deed's home ("Breezehome"); "" for a Thane's charter
        std::string   player;   // the player's name
        std::string   date;     // the day it was given, in words ("17th of Frostfall")
        std::string   language = "en";
        std::uint32_t seed = 1;
    };

    // the charter: parchment, its kind and heading, the arms (any size, alpha kept; nullptr: a wax seal stands in), the
    // grant in three lines, the day and who gave it, and a wax seal at the foot
    texture::Image DrawCharter(const CharterSpec& a_spec, const poster::Fonts& a_fonts, const texture::Image* a_arms);
    std::string    DescribeCharter(const CharterSpec& a_spec, std::string_view a_armsHash);

    // ---- what is kept ---------------------------------------------------------------------------------------------
    struct Portrait
    {
        std::uint32_t             id = 0;
        std::string               key;    // the person's FormKey
        std::string               name;
        double                    ordered = 0, ready = 0;  // game days
        std::vector<std::uint8_t> ink;    // kInk * kInk, the likeness's ink
        std::uint32_t             placed = 0;  // the placed object (cosave::PlacedTable), 0 when not hung
        std::string               home;
        bool                      Ready(double a_now) const { return a_now >= ready; }
        texture::Image            Ink() const;  // as DrawPortrait takes it
        void                      SetInk(const texture::Image& a_ink);
    };

    struct Charter
    {
        std::uint32_t id = 0;
        CharterKind   kind = CharterKind::Thane;
        std::string   hold, home;
        std::string   key;      // the letter it came with, so each comes once
        double        days = 0;
        std::uint32_t placed = 0;
        std::string   homeHung;  // where it hangs
    };

    struct WritingBox
    {
        std::uint32_t id = 0;
        std::string   home;      // the home's cells, as DovahHub gives them (one box a home)
        std::uint32_t placed = 0;
    };

    class Table
    {
    public:
        static constexpr std::uint32_t kVersion = 1;

        Portrait&       AddPortrait(Portrait a_portrait);           // gives it the next id
        Charter*        AddCharter(Charter a_charter);              // nullptr when one with its key exists
        WritingBox&     BoxFor(std::string_view a_home);            // made when missing
        Portrait*       FindPortrait(std::uint32_t a_id);
        Charter*        FindCharter(std::uint32_t a_id);
        WritingBox*     FindBox(std::uint32_t a_id);
        const Portrait* PortraitOf(std::string_view a_key) const;   // the one of that person, if any

        const std::vector<Portrait>&   Portraits() const { return _portraits; }
        const std::vector<Charter>&    Charters() const { return _charters; }
        const std::vector<WritingBox>& Boxes() const { return _boxes; }
        std::vector<Portrait>&         Portraits() { return _portraits; }
        std::vector<Charter>&          Charters() { return _charters; }
        void                           Clear();

        std::vector<std::uint8_t> Write() const;
        bool                      Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version);

    private:
        std::vector<Portrait>   _portraits;
        std::vector<Charter>    _charters;
        std::vector<WritingBox> _boxes;
        std::uint32_t           _nextId = 1;
    };
}
