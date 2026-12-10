#pragma once

#include <array>
#include <cstdint>
#include <string_view>

// DovahHubKeepsakes.esp's forms, by local ID (tools/esp/make_yaml.py writes them; tests/esp checks the two agree), and
// the game's own forms Keepsakes places as their own objects. Nothing here is copied into our plugin.
namespace keepsakes::forms
{
    inline constexpr std::string_view kPlugin = "DovahHubKeepsakes.esp";

    inline constexpr std::uint32_t kEspVersion = 0x800;      // GLOB DKS_EspVersion
    inline constexpr std::uint32_t kTrophyPlaque = 0x801;    // ACTI: the board under a trophy
    inline constexpr std::uint32_t kPoster = 0x802;          // ACTI: a wanted poster on a wall
    inline constexpr std::uint32_t kPosterTorn = 0x803;      // ACTI: its torn remains
    inline constexpr std::uint32_t kMaskMount = 0x804;       // STAT: holds a dragon priest mask
    inline constexpr std::uint32_t kClubMount = 0x805;       // STAT: holds a giant's club
    inline constexpr std::uint32_t kMailbox = 0x806;         // ACTI: the old mailbox (DKS-24), no model since DKS-70: kept so an older save's are taken down
    inline constexpr std::uint32_t kGuestQuest = 0x807;      // QUST DKS_GuestQuest: guests' aliases (DKS-25)
    inline constexpr std::uint32_t kGuestSlots = 4;
    inline constexpr std::uint32_t kPedestalSmall = 0x808;   // STAT: Hearthfire's small trophy pedestal, by path (DKS-44)
    inline constexpr std::uint32_t kPedestalLarge = 0x809;   // STAT: its large one
    inline constexpr std::uint32_t kPictureFrame = 0x80A;    // ACTI: a portrait in its frame (DKS-62)
    inline constexpr std::uint32_t kCharterFrame = 0x80B;    // ACTI: a charter in its frame (DKS-63)
    inline constexpr std::uint32_t kWritingBox = 0x80C;      // ACTI: a writing box on a table (DKS-64)
    inline constexpr std::uint32_t kLetterFirst = 0x810;     // BOOK DKS_Letter00..63: the sealed letters' pool
    inline constexpr std::uint32_t kLetterCount = 64;
    inline constexpr std::uint32_t kPosterKeepsakeFirst = 0x860;  // BOOK DKS_PosterKeepsake00..31: torn-down posters
    inline constexpr std::uint32_t kPosterKeepsakeCount = 32;
    inline constexpr std::uint32_t kSealedFirst = 0x880;     // BOOK DKS_Sealed00..15: the player's letters, sealed (DKS-24)
    inline constexpr std::uint32_t kSealedCount = 16;
    inline constexpr std::uint32_t kExpectedEspVersion = 6;

    // A form in another plugin, by its local ID
    struct GameForm
    {
        std::string_view plugin;
        std::uint32_t    local;
    };

    // the game's own sandbox package an invited guest wanders the home on (DKS-25: DKS_GuestQuest's aliases)
    inline constexpr GameForm kGuestPackage{ "Skyrim.esm", 0x0BFB6B };  // DefaultSandboxCurrentLocation1024

    // The trophy families of trophy-room.md's first set, and what shows each one on the wall: a Hearthfire trophy
    // static (HearthFires.esm, in every AE install), or for the three Hearthfire lacks, the game's own object on our
    // mount or plaque. Keys are what the trophy record stores.
    enum class Display : std::uint8_t
    {
        HearthfireStatic,  // `form` is the trophy static, placed on our plaque
        OnPlaque,          // `form` is a game object (the mammoth skull) placed on our plaque
        OnMaskMount,       // `form` is a dragon priest mask (ARMO) placed on our mask mount
        OnClubMount,       // `form` is a giant's club (WEAP) placed on our club mount
    };

    struct TrophyFamily
    {
        std::string_view key;
        GameForm         form;
        Display          display;
    };

    inline constexpr std::array<TrophyFamily, 16> kTrophyFamilies{ {
        { "bear", { "HearthFires.esm", 0x015BD2 }, Display::HearthfireStatic },         // BYOHHouseTrophy01BearNEW
        { "snowBear", { "HearthFires.esm", 0x015BD3 }, Display::HearthfireStatic },     // BYOHHouseTrophy13BearSnowNEW
        { "sabreCat", { "HearthFires.esm", 0x00A8FA }, Display::HearthfireStatic },     // BYOHHouseTrophy06SabreCatNEW
        { "wolf", { "HearthFires.esm", 0x015BE6 }, Display::HearthfireStatic },         // BYOHHouseTrophy21WolfRedNEW (every wolf is WolfRace)
        { "troll", { "HearthFires.esm", 0x015BE2 }, Display::HearthfireStatic },        // BYOHHouseTrophy11TrollCaveNEW
        { "frostTroll", { "HearthFires.esm", 0x015BE3 }, Display::HearthfireStatic },   // BYOHHouseTrophy10TrollFrostNEW
        { "mammoth", { "Skyrim.esm", 0x073CE9 }, Display::OnPlaque },                   // BoneMammothSkull2
        { "giant", { "Skyrim.esm", 0x0461DA }, Display::OnClubMount },                  // CrGiantClub
        { "dragon", { "HearthFires.esm", 0x015BD5 }, Display::HearthfireStatic },       // BYOHHouseTrophy18DragonSkullNEW
        // ArmorDragonPriestMaskSteelHelmet: the default; the DLL shows the priest's own mask when the kill had one
        { "dragonPriest", { "Skyrim.esm", 0x061CC9 }, Display::OnMaskMount },
        { "dwemer", { "HearthFires.esm", 0x015BD8 }, Display::HearthfireStatic },       // BYOHHouseTrophy08DwarvenSphereNEW
        { "frostbiteSpider", { "HearthFires.esm", 0x00A9DF }, Display::HearthfireStatic },  // BYOHHouseTrophy20FrostbiteSpiderNEW
        { "chaurus", { "HearthFires.esm", 0x00A8F8 }, Display::HearthfireStatic },      // BYOHHouseTrophy14ChaurusNEW
        { "horker", { "HearthFires.esm", 0x00A8FC }, Display::HearthfireStatic },       // BYOHHouseTrophy05HorkerNEW
        { "slaughterfish", { "HearthFires.esm", 0x015BE0 }, Display::HearthfireStatic },  // BYOHHouseTrophy25SlaughterFishNEW
        { "mudcrab", { "HearthFires.esm", 0x00A8FF }, Display::HearthfireStatic },      // BYOHHouseTrophy23MudcrabNEW
    } };
}
