#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

// Worldspace maps drawn from the terrain heights in the installed plugins. Plain file work
// only (no game calls or locks), so it runs on a background thread; main.cpp collects the
// load order and worldspaces on the game thread first.
namespace WorldMap
{
    // One worldspace to draw, identified the way FormKey does: the plugin
    // that first defines it and its local FormID (e.g. Skyrim.esm, 0x3C).
    struct World
    {
        std::string key;          // FormKey, e.g. "Skyrim.esm|0000003C"
        std::string plugin;       // defining plugin's file name
        std::uint32_t localId{};  // FormID without its load-order index
    };

    struct Request
    {
        std::filesystem::path dataDirectory;    // the game's Data folder
        std::filesystem::path outputDirectory;  // Data/SKSE/Plugins/DovahHub/pictures/maps (DHUB-239)
        std::vector<std::string> loadOrder;     // plugin file names, in load order
        std::vector<World> worlds;
    };

    // A finished picture. The edges are world coordinates (x east, y north),
    // so the page places anything with one scale and offset.
    struct Image
    {
        std::string key;
        std::string file;       // file name inside the output directory
        std::string signature;  // changes whenever the picture is redrawn
        int width{};
        int height{};
        float left{};
        float right{};
        float top{};
        float bottom{};
        bool fromCache{};
    };

    using Log = std::function<void(const std::string&)>;
    using Ready = std::function<void(const Image&)>;

    // Reads every plugin once, then renders each requested world and calls ready() as each
    // image is written or found in the cache. Worlds without landscape are skipped. Never throws.
    void Build(const Request& request, const Log& log, const Ready& ready);
}
