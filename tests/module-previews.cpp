// DHUB-51: the module creature previews' rules (src/ModulePreviews.h): the JSON a module may send, the cache key
// of a look, each module's limits, handles dropped on load, capture tickets, and the crop and scale of a capture.
// Built with DovahHub and run after every build (xmake target dhub-module-preview-tests).
#include "ModulePreviews.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

// Always on, whatever the build defines (assert is gone in release builds).
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

using namespace DovahHub::ModulePreviews;

static std::optional<Spec> Parse(const std::string& a_json)
{
    std::string why;
    return ParseSpec(a_json, why);
}

static std::string Why(const std::string& a_json)
{
    std::string why;
    CHECK(!ParseSpec(a_json, why));
    return why;
}

int main()
{
    // A loaded actor.
    auto actor = Parse(R"({"actor":"Skyrim.esm|0x109E3"})");
    CHECK(actor && actor->kind == Spec::Kind::Actor && actor->actor == "Skyrim.esm|0x109E3" && !actor->head);
    CHECK(Parse(R"({"actor":"DovahStable.esp|1A2B","frame":"head","pose":"default"})")->head);

    // A copy built from records, with a saddle and a coat.
    auto files = Parse(R"({"base":"Skyrim.esm|0x68D6E","race":"Skyrim.esm|0x131FD","sex":1,"skin":"Skyrim.esm|0x6C0E2",
        "armor":["Skyrim.esm|0x8B3B3"],"overrides":[{"match":"actors/horse/horse_body","diffuse":"textures/DovahStable/coats/grey.dds"}]})");
    CHECK(files && files->kind == Spec::Kind::Files && files->sex == 1 && files->armor.size() == 1 && files->overrides.size() == 1);
    CHECK(files->overrides[0].diffuse == "textures\\DovahStable\\coats\\grey.dds");  // backslashes, as the game's paths
    auto plain = Parse(R"({"base":"Skyrim.esm|0x68D6E"})");
    CHECK(plain && plain->race.empty() && plain->skin.empty() && plain->sex == 0);

    // The same look is the same key; any difference is another copy.
    CHECK(files->Key() == Parse(R"({"base":"Skyrim.esm|0x68D6E","race":"Skyrim.esm|0x131FD","sex":1,"skin":"Skyrim.esm|0x6C0E2",
        "armor":["Skyrim.esm|0x8B3B3"],"overrides":[{"match":"actors/horse/horse_body","diffuse":"textures\\DovahStable\\coats\\grey.dds"}],"frame":"head"})")->Key());
    CHECK(files->Key() != plain->Key());
    CHECK(Parse(R"({"base":"Skyrim.esm|0x68D6E","sex":1})")->Key() != plain->Key());
    CHECK(actor->Key() != Parse(R"({"actor":"Skyrim.esm|0x109E4"})")->Key());

    // What a module can't ask for.
    CHECK(Why("not json") == "not a JSON object");
    CHECK(Why(R"({})").find("either") != std::string::npos);
    CHECK(Why(R"({"actor":"Skyrim.esm|0x1","base":"Skyrim.esm|0x2"})").find("either") != std::string::npos);
    CHECK(Why(R"({"actor":"0x109E3"})").find("record key") != std::string::npos);
    CHECK(Why(R"({"actor":"Skyrim.esm|0xZZ"})").find("record key") != std::string::npos);
    CHECK(Why(R"({"actor":"Skyrim.esm|0x123456789"})").find("record key") != std::string::npos);
    CHECK(Why(R"({"base":"Skyrim.esm|0x1","sex":2})").find("sex") != std::string::npos);
    CHECK(Why(R"({"base":"Skyrim.esm|0x1","armor":"Skyrim.esm|0x2"})").find("armor") != std::string::npos);
    CHECK(Why(R"({"base":"Skyrim.esm|0x1","armor":["a","b","c","d","e","f","g","h","i"]})").find("armor") != std::string::npos);
    CHECK(Why(R"({"actor":"Skyrim.esm|0x1","overrides":[]})").find("not to a live actor") != std::string::npos);
    for (const char* diffuse : { "meshes\\x.dds", "textures\\x.png", "textures\\..\\..\\x.dds", "C:\\textures\\x.dds", "textures\\x" }) {
        nlohmann::json json = { { "base", "Skyrim.esm|0x1" } };
        json["overrides"] = nlohmann::json::array({ nlohmann::json{ { "match", "body" }, { "diffuse", diffuse } } });
        CHECK(!Parse(json.dump()));
    }
    CHECK(Why(R"({"base":"Skyrim.esm|0x1","overrides":[{"diffuse":"textures\\x.dds"}]})").find("override") != std::string::npos);
    CHECK(Why(R"({"actor":"Skyrim.esm|0x1","frame":"side"})").find("frame") != std::string::npos);
    CHECK(Why(R"({"actor":"Skyrim.esm|0x1","pose":"rear"})").find("pose") != std::string::npos);

    // Overrides match a shape name, or the start of a diffuse path, either slash, with or without textures\.
    CHECK(OverrideMatches("HorseBody", "horsebody", "textures\\actors\\horse\\horse.dds"));
    CHECK(OverrideMatches("actors/horse/horse", "Mane", "textures\\actors\\horse\\horse_d.dds"));
    CHECK(OverrideMatches("textures\\actors\\horse\\", "Mane", "Textures\\Actors\\Horse\\horsemane.dds"));
    CHECK(!OverrideMatches("actors\\horse\\horse_d", "Body", "textures\\actors\\horse\\horsemane.dds"));
    CHECK(!OverrideMatches("", "Body", "textures\\x.dds"));

    // Element ids.
    CHECK(IsElementId("ds-card-3") && IsElementId("horse_model") && !IsElementId("") && !IsElementId("a b") && !IsElementId("#x") &&
           !IsElementId(std::string(65, 'a')));

    // Limits: two live actors per module per session; the same one again is fine; another module has its own.
    Registry registry;
    std::uint32_t h1 = 0, h2 = 0, h3 = 0, h4 = 0, h5 = 0;
    auto live = [](const char* key) { Spec s; s.kind = Spec::Kind::Actor; s.actor = key; return s; };
    CHECK(registry.Add("stable", live("A|0x1"), true, h1) == Registry::Added::Ok && h1 != 0);
    CHECK(registry.Add("stable", live("A|0x2"), true, h2) == Registry::Added::Ok && h2 != h1);
    CHECK(registry.Add("stable", live("A|0x3"), true, h3) == Registry::Added::LiveLimit && h3 == 0);
    CHECK(registry.Add("stable", live("A|0x1"), true, h3) == Registry::Added::Ok);
    CHECK(registry.Add("pets", live("A|0x3"), true, h4) == Registry::Added::Ok);
    // An actor that isn't loaded is shown from records, which isn't a live copy.
    CHECK(registry.Add("stable", live("A|0x9"), false, h5) == Registry::Added::Ok);
    CHECK(registry.LiveActors("stable") == 2 && registry.Count() == 5);
    CHECK(registry.Find(h2)->module == "stable" && registry.Find(h4)->module == "pets" && !registry.Find(999));
    CHECK(registry.Remove(h2) && !registry.Remove(h2) && !registry.Find(h2));
    // A load drops every handle; the session's limits stay, because the copies stay.
    CHECK(registry.Clear() == 4 && registry.Count() == 0 && registry.LiveActors("stable") == 2);
    CHECK(registry.Add("stable", live("A|0x3"), true, h3) == Registry::Added::LiveLimit);
    std::uint32_t again = 0;
    CHECK(registry.Add("stable", live("A|0x1"), true, again) == Registry::Added::Ok && again > h5);  // handles never repeat

    // Looks from records: from 0.98.2 (DHUB-77) there's no limit; unused copies are let go (preview-lifetime.cpp).
    for (int i = 0; i < kFileCopiesPerModule; ++i) {
        Spec s = *plain;
        s.sex = 0;
        s.base = "Skyrim.esm|0x" + std::to_string(100 + i);
        std::uint32_t h = 0;
        CHECK(registry.Add("stable", s, false, h) == Registry::Added::Ok);
    }
    Spec extra = *plain;
    extra.base = "Skyrim.esm|0x999";
    std::uint32_t h = 0;
    CHECK(registry.Add("stable", extra, false, h) == Registry::Added::Ok && h != 0);  // the 49th look
    extra.base = "Skyrim.esm|0x100";
    CHECK(registry.Add("stable", extra, false, h) == Registry::Added::Ok);
    CHECK(registry.FileLooks("stable") == kFileCopiesPerModule + 1 && registry.FileLooks("pets") == 0);
    // A handle names its look until it's released: what keeps a copy from being let go.
    extra.base = "Skyrim.esm|0x999";
    CHECK(registry.UsesLook("stable", extra.Key()) && !registry.UsesLook("pets", extra.Key()));
    CHECK(registry.Remove(h) && registry.UsesLook("stable", extra.Key()));  // 0x999's own handle is still there
    Spec gone = *plain;
    gone.base = "Skyrim.esm|0x777";
    std::uint32_t hg = 0;
    CHECK(registry.Add("stable", gone, false, hg) == Registry::Added::Ok && registry.UsesLook("stable", gone.Key()));
    CHECK(registry.Remove(hg) && !registry.UsesLook("stable", gone.Key()));

    // Capture tickets: unique, per session and across sessions; the path only once it's saved.
    Captures captures(1762858800);
    const auto t1 = captures.Begin("stable"), t2 = captures.Begin("stable");
    CHECK(t1 != t2 && (t1 >> 20) == 1762858800ull);
    CHECK(Captures(1762858801).Begin("stable") != t1);
    CHECK(captures.State(t1) == CaptureState::Pending && std::string(captures.Path(t1)).empty());
    CHECK(captures.PathOf(t1) == "modules/stable/captures/" + std::to_string(t1) + ".png");
    captures.Finish(t1, true);
    captures.Finish(t2, false, "its box isn't on screen (scrolled out of view, or its tab is hidden)");
    captures.Finish(t1, false, "late");  // once finished it stays
    CHECK(captures.State(t1) == CaptureState::Saved && captures.Path(t1) == captures.PathOf(t1) && captures.Reason(t1).empty());
    CHECK(captures.State(t2) == CaptureState::Failed && std::string(captures.Path(t2)).empty());
    CHECK(captures.Reason(t2) == "its box isn't on screen (scrolled out of view, or its tab is hidden)" && captures.Reason(12345).empty());  // DHUB-112: why
    CHECK(captures.State(12345) == CaptureState::Unknown);
    // DHUB-240: an API 1.1 module's (and DovahHub's own) capture is modules/<id>/<ticket>.png in the pictures folder; an
    // API 1.0 module's stays modules/<id>/captures/<ticket>.png in the page folder.
    const std::filesystem::path pageFolder = "Data/PrismaUI/views/DovahHub", picturesFolder = "Data/SKSE/Plugins/DovahHub/pictures";
    const auto t3 = captures.Begin("stable", true);
    CHECK(captures.PathOf(t3) == "modules/stable/" + std::to_string(t3) + ".png" && captures.InPictures(t3) && !captures.InPictures(t1));
    CHECK(captures.FileOf(t3, pageFolder, picturesFolder) == picturesFolder / "modules" / "stable" / (std::to_string(t3) + ".png"));
    CHECK(captures.FileOf(t1, pageFolder, picturesFolder) == pageFolder / "modules" / "stable" / "captures" / (std::to_string(t1) + ".png"));
    CHECK(captures.FileOf(12345, pageFolder, picturesFolder).empty() && !captures.InPictures(12345));
    CHECK(std::string(captures.Path(t3)).empty());
    captures.Finish(t3, true);
    CHECK(captures.Path(t3) == captures.PathOf(t3));

    // Crop to the asked aspect, centred.
    CHECK((CropToAspect(400, 300, 100, 100) == Rect{ 50, 0, 300, 300 }));
    CHECK((CropToAspect(300, 400, 200, 100) == Rect{ 0, 125, 300, 150 }));
    CHECK((CropToAspect(320, 180, 16, 9) == Rect{ 0, 0, 320, 180 }));
    CHECK((CropToAspect(0, 10, 1, 1) == Rect{}));

    // Scale down by averaging; never up.
    // 4 x 2: the left half red 0, the right half red 200.
    std::vector<std::uint8_t> pixels(4 * 2 * 4);
    for (int y = 0; y < 2; ++y) {
        for (int x = 0; x < 4; ++x) {
            pixels[(y * 4 + x) * 4 + 0] = static_cast<std::uint8_t>(x < 2 ? 0 : 200);
            pixels[(y * 4 + x) * 4 + 3] = 255;
        }
    }
    const auto half = CropAndScale(pixels, 4, 2, Rect{ 0, 0, 4, 2 }, 2, 1);
    CHECK(half.size() == 8 && half[0] == 0 && half[4] == 200 && half[3] == 255);
    const auto mid = CropAndScale(pixels, 4, 2, Rect{ 1, 0, 2, 2 }, 1, 1);
    CHECK(mid.size() == 4 && mid[0] == 100);
    CHECK(CropAndScale(pixels, 4, 2, Rect{ 0, 0, 4, 2 }, 8, 2).empty());  // bigger than the shown box
    CHECK(CropAndScale(pixels, 4, 2, Rect{ 2, 0, 4, 2 }, 1, 1).empty());  // outside
    CHECK(CropAndScale(pixels, 5, 2, Rect{ 0, 0, 4, 2 }, 1, 1).empty());  // wrong size

    std::cout << "PASS module previews: the JSON a module may send, one key per look, two live actors per module and no looks limit (from 0.98.2), "
                 "handles dropped on load, unique capture tickets in the pictures or the page folder, crop and scale (never up)\n";
    return 0;
}
