// DHUB-239: src/PicturePaths.h, the picture request's rules, on real files under build/. A portrait, a map, a story
// photo and a kept poster are read from DovahHub's pictures folder (SKSE/Plugins/DovahHub/pictures) and sent as data
// URLs; a picture left only in the old page folder isn't found there; anything else the page might ask for is refused.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "PicturePaths.h"

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

namespace
{
    namespace fs = std::filesystem;
    using namespace DovahHub::PicturePaths;

    void Write(const fs::path& a_file, const std::string& a_bytes)
    {
        fs::create_directories(a_file.parent_path());
        std::ofstream(a_file, std::ios::binary | std::ios::trunc) << a_bytes;
    }
}

int main(int argc, char** argv)
{
    const fs::path base = argc > 1 ? fs::path(argv[1]) : fs::path("build/picture-paths-test");
    std::error_code error;
    fs::remove_all(base, error);
    const auto pictures = base / "Data" / "SKSE" / "Plugins" / "DovahHub" / "pictures";
    const auto page = base / "Data" / "PrismaUI" / "views" / "DovahHub";

    // Base64 as the page decodes it.
    CHECK(Base64({}) == "");
    CHECK(Base64({ 'M' }) == "TQ==");
    CHECK(Base64({ 'M', 'a' }) == "TWE=");
    CHECK(Base64({ 'M', 'a', 'n' }) == "TWFu");

    // The four folders, and nothing else.
    CHECK(FolderUnder(pictures, "portraits") == pictures / "portraits");
    CHECK(FolderUnder(pictures, "maps") == pictures / "maps");
    CHECK(FolderUnder(pictures, "story-photos") == pictures / "story-photos");
    CHECK(FolderUnder(pictures, "keepsakes") == pictures / "keepsakes");
    CHECK(FolderUnder(pictures, "modules").empty());
    CHECK(FolderUnder(pictures, "").empty());
    CHECK(FolderUnder({}, "portraits").empty());

    // Each kind is read from the new folder.
    Write(pictures / "portraits" / "Skyrim.esm_00013BBF.png", "Man");
    Write(pictures / "maps" / "Skyrim.esm_0000003C.png", "Ma");
    Write(pictures / "story-photos" / "0123456789abcdef-42.jpg", "M");
    Write(pictures / "keepsakes" / "poster-7-1700000000000.png", "Man");
    std::uintmax_t size = 0;
    const auto portrait = Parse("portraits/Skyrim.esm_00013BBF.png", pictures);
    CHECK(portrait && portrait.file == pictures / "portraits" / "Skyrim.esm_00013BBF.png");
    CHECK(ReadDataUrl(portrait, &size) == "data:image/png;base64,TWFu" && size == 3);
    CHECK(ReadDataUrl(Parse("maps/Skyrim.esm_0000003C.png", pictures)) == "data:image/png;base64,TWE=");
    CHECK(ReadDataUrl(Parse("story-photos/0123456789abcdef-42.jpg", pictures)) == "data:image/jpeg;base64,TQ==");
    CHECK(ReadDataUrl(Parse("keepsakes/poster-7-1700000000000.png", pictures)) == "data:image/png;base64,TWFu");
    CHECK(Parse("portraits/A.JPEG", pictures).mime == std::string("image/jpeg"));

    // A picture only in the old page folder isn't read from there: the start moves it first.
    Write(page / "portraits" / "old-only.png", "old");
    Write(page / "modules" / "keepsakes" / "made" / "poster-1-1.png", "old");
    const auto oldOnly = Parse("portraits/old-only.png", pictures);
    CHECK(oldOnly && ReadDataUrl(oldOnly, &size).empty() && size == 0);
    CHECK(!Parse("modules/keepsakes/made/poster-1-1.png", pictures));

    // Refused: other folders, paths out of the folder, hidden or odd names, other types, no folder at all.
    for (const char* refused : { "modules/x.png", "portraits/../x.png", "portraits/a/b.png", "portraits/.hidden.png",
                                 "portraits/x.gif", "portraits/x", "portraits/", "x.png", "", "PORTRAITS/x.png",
                                 "maps/x.png ", "portraits/x%2F.png", "portraits/C:x.png" }) {
        CHECK(!Parse(refused, pictures));
    }
    CHECK(!Parse("portraits/" + std::string(201, 'a') + ".png", pictures));

    // Empty files and missing ones come back empty (the page shows its placeholder).
    Write(pictures / "portraits" / "empty.png", "");
    CHECK(ReadDataUrl(Parse("portraits/empty.png", pictures)).empty());
    CHECK(ReadDataUrl(Parse("portraits/missing.png", pictures)).empty());

    fs::remove_all(base, error);
    std::puts("PASS picture-paths: portraits, maps, story photos and kept posters read from SKSE/Plugins/DovahHub/pictures; the old folder and anything else refused");
    return 0;
}
