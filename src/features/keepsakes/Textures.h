#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "core/texture/Image.h"

// Pictures made into game textures (DKS-4), DovahHeraldry's route (src/plugin/Textures.cpp there): drawn natively on a
// worker thread, BC3 with mips, written to Data\textures\DovahHubKeepsakes\made\<hash>-<w>x<h>.dds under a new name
// for every new drawing (the game caches textures by path), announced on the game thread, and the files no longer
// wanted deleted. Every object keeps its own slot ("poster:Riften:2", "plaque:5"), so two posters never share a file
// unless their drawings are the same.
namespace keepsakes::textures
{
    using Draw = std::function<texture::Image()>;  // runs on the worker; must not touch the game

    // kDataLoaded: the folder and the worker
    void Init();

    // Game thread. The texture this slot should show: a_description is everything that decides its pixels (its hash
    // names the file), a_draw makes them. Nothing happens when the slot already shows it; when the file is on disk
    // it is current at once; otherwise it is drawn on the worker and announced when written.
    void Want(std::string_view a_slot, std::string_view a_description, int a_width, int a_height, Draw a_draw);

    // Game thread. The slot is gone (the object was removed): its file goes at the next cleanup.
    void Forget(std::string_view a_slot);

    // Game thread: every slot forgotten (a save is unloaded)
    void Clear();

    // Any thread. The slot's current texture as the game names it ("textures\DovahHubKeepsakes\made\....dds"), or nullopt.
    std::optional<std::string> Current(std::string_view a_slot);

    // Game thread: called with the slot and the path each time a slot's new texture is current
    void OnReady(std::function<void(const std::string&, const std::string&)> a_listener);
}
