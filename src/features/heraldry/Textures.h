#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

// The in-world textures (DHR-29, docs/DESIGN.md §13): the design shown drawn on cloth for the banners, the arms
// painted for the shield's face (DHR-35), and the cape in the field's colour with the arms (DHR-36). The player's, and
// since DHR-41 a follower's who wears our shield or cape or owns a standing banner (actor: "player" or their key).
// Each is drawn by lunasvg on a worker thread and written as BC3 to Data\textures\DovahHeraldry\arms\<hash>-1024.dds.
// A new design gets a new file (the game caches by path); an old one is deleted once its replacement is ready. Nothing
// else is kept: another save's textures are drawn again when that save loads.
namespace dovah::Textures
{
    enum class Kind
    {
        Cloth,    // "cloth": the design shown, arms as a banner of arms or the player's banner itself
        Painted,  // "painted": the arms on the shield's face
        Cape,     // "cape": the cape's cloth, the field's colour with the arms on the upper back
        Barding,  // "barding": a horse's barding, both flanks (DHR-42)
        Tabard,   // "tabard": the tabard's front and back panels, trimmed in gold (silver for arms bearing silver and no gold) (DHR-23)
        kCount
    };

    // kDataLoaded: the folder and the worker
    void Init();

    // Game thread. The drawing this actor now shows for this kind, or nullopt for none (which forgets the actor's
    // texture). Nothing happens when it is the current texture already; when its file exists it is current at once;
    // otherwise it is drawn on the worker after a short pause (edits come in bursts while a layer is dragged) and
    // announced when written.
    void Refresh(std::string_view a_actor, Kind a_kind, const std::optional<std::string>& a_svg);
    inline void Refresh(Kind a_kind, const std::optional<std::string>& a_svg) { Refresh("player", a_kind, a_svg); }

    // Game thread: every actor's textures forgotten (a save is unloaded)
    void Clear();

    // Any thread. The actor's current texture of this kind as the game names it ("textures\DovahHeraldry\arms\....dds"),
    // or nullopt.
    std::optional<std::string> Current(std::string_view a_actor, Kind a_kind);
    inline std::optional<std::string> Current(Kind a_kind = Kind::Cloth) { return Current("player", a_kind); }

    // DHR-101: whether the textures are worn (the Weathered finish). Any thread; set as the settings are read or saved.
    void SetWorn(bool a_worn);

    // DHR-47: the path a drawing's texture gets, as the game names it; that file on disk; the textures' width and height
    std::string           PathFor(std::string_view a_svg, Kind a_kind);
    std::filesystem::path FileOf(std::string_view a_gamePath);
    int                   Size();

    // Game thread: called with the actor, the kind and the path each time a new texture is current
    void OnReady(std::function<void(const std::string&, Kind, const std::string&)> a_listener);
}
