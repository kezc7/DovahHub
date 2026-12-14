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

    // DHUB-240: a module's captures, modules/<id>/<name> in pictures/modules/<id>; the old captures/ path names the same file.
    CHECK(ModuleFolderUnder(pictures, "stable") == pictures / "modules" / "stable");
    CHECK(ModuleFolderUnder(pictures, "Stable").empty() && ModuleFolderUnder(pictures, "").empty() && ModuleFolderUnder({}, "stable").empty());
    CHECK(ModuleFolderUnder(pictures, std::string(33, 'a')).empty() && !ModuleFolderUnder(pictures, std::string(32, 'a')).empty());
    Write(pictures / "modules" / "stable" / "7452338700288001.png", "Man");
    Write(pictures / "modules" / "dovahhub" / "7452338700288002.png", "Ma");
    const auto capture = Parse("modules/stable/7452338700288001.png", pictures);
    CHECK(capture && capture.file == pictures / "modules" / "stable" / "7452338700288001.png" && capture.folder == "modules/stable");
    CHECK(ReadDataUrl(capture) == "data:image/png;base64,TWFu");
    const auto kept = Parse("modules/stable/captures/7452338700288001.png", pictures);
    CHECK(kept && kept.file == capture.file && ReadDataUrl(kept) == "data:image/png;base64,TWFu");
    CHECK(ReadDataUrl(Parse("modules/dovahhub/7452338700288002.png", pictures)) == "data:image/png;base64,TWE=");
    // Only in the page folder (an API 1.0 module's): not read from there.
    Write(page / "modules" / "pets" / "captures" / "1.png", "old");
    CHECK(ReadDataUrl(Parse("modules/pets/captures/1.png", pictures)).empty());
    for (const char* refused : { "modules/stable", "modules/stable/", "modules/stable/captures", "modules/stable/captures/",
                                 "modules/Stable/1.png", "modules/../1.png", "modules/stable/../1.png", "modules/stable/captures/../1.png",
                                 "modules/stable/a/1.png", "modules/stable/captures/a/1.png", "modules//1.png", "modules/stable/1.gif",
                                 "modules/st able/1.png", "modules/stable/.1.png" }) {
        CHECK(!Parse(refused, pictures));
    }

    // Empty files and missing ones come back empty (the page shows its placeholder).
    Write(pictures / "portraits" / "empty.png", "");
    CHECK(ReadDataUrl(Parse("portraits/empty.png", pictures)).empty());
    CHECK(ReadDataUrl(Parse("portraits/missing.png", pictures)).empty());

    fs::remove_all(base, error);
    std::puts("PASS picture-paths: portraits, maps, story photos, kept posters and module captures read from SKSE/Plugins/DovahHub/pictures; the old folder and anything else refused");
    return 0;
}
