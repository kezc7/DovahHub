#include <filesystem>
#include <fstream>
// The Herald page's native side outside the game: reads one request per line on stdin,
//   {"request":"state","payload":{...}}
// and writes the reply on stdout, one line each, through the same code the DLL uses (core/heraldry/Requests). The
// arms live in memory for the run. tools/relay/serve.cjs puts it behind a local page for checking in a browser.
//   dovahheraldry-relay [--name Ysolda] [--race nord] [--stone warrior] [--language de]
#include <cstdio>
#include <iostream>
#include <random>
#include <string>

#include "core/ArmsStore.h"
#include "core/BannerStore.h"
#include "core/Settings.h"
#include "core/Json.h"
#include "core/heraldry/Requests.h"
#include "core/heraldry/Pack.h"

using namespace dovah;
using namespace dovah::heraldry;

int main(int argc, char** argv)
{
    Character who{ "Ysolda", "nord", "", "relay" };
    Settings  settings;
    // DHR-41: followers to show in the party, as "key=name" (--party "Skyrim.esm|0xA2C94=Lydia")
    std::vector<PartyMember> party;
    std::optional<PartyMember> spouse;  // DHR-21: --spouse "key=name"
    Earned                     earned;  // DHR-20: --earned dragon
    std::optional<Family>      family;  // DHR-49: --family '<GetFamilyJson's reply>'
    const std::uint32_t      game = 1;  // one game for the relay's whole run
    for (int i = 1; i + 1 < argc; i += 2) {
        const std::string key = argv[i];
        if (key == "--name") who.name = argv[i + 1];
        else if (key == "--race") who.race = argv[i + 1];
        else if (key == "--stone") who.stone = argv[i + 1];
        else if (key == "--party") {
            const std::string one = argv[i + 1];
            const auto        at = one.find('=');
            if (at != std::string::npos) party.push_back({ one.substr(0, at), one.substr(at + 1) });
        }
        else if (key == "--spouse") {
            const std::string one = argv[i + 1];
            const auto        at = one.find('=');
            if (at != std::string::npos) spouse = PartyMember{ one.substr(0, at), one.substr(at + 1) };
        }
        else if (key == "--earned") {
            for (int g = 0; g < static_cast<int>(Grant::kCount); ++g)
                if (Name(static_cast<Grant>(g)) == argv[i + 1]) earned.Add(static_cast<Grant>(g));
        }
        else if (key == "--family") family = ParseFamily(argv[i + 1]);
        else if (key == "--packs") {
            // DHR-51: a folder of packs, read as the DLL reads Data/SKSE/Plugins/DovahHeraldry/Charges (without its limits'
            // log): each subfolder a pack, each .svg a charge, pack.json their names
            namespace fs = std::filesystem;
            std::error_code ec;
            for (const auto& folder : fs::directory_iterator(argv[i + 1], ec)) {
                if (!folder.is_directory(ec)) continue;
                std::vector<PackCharge> charges;
                for (const auto& file : fs::directory_iterator(folder.path(), ec)) {
                    if (file.path().extension() != ".svg") continue;
                    std::ifstream in(file.path(), std::ios::binary);
                    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                    auto r = ReadChargeSvg(text);
                    if (r.parts.empty()) { std::cerr << "packs: " << file.path().string() << ": " << r.why << "\n"; continue; }
                    PackCharge c;
                    c.pack = PackSlug(folder.path().filename().string());
                    c.name = PackSlug(file.path().stem().string());
                    c.english = c.name;
                    c.labels["en"] = file.path().stem().string();
                    c.parts = std::move(r.parts);
                    charges.push_back(std::move(c));
                }
                std::ifstream     names(folder.path() / "pack.json", std::ios::binary);
                const std::string json((std::istreambuf_iterator<char>(names)), std::istreambuf_iterator<char>());
                ApplyPackNames(charges, json);
                for (auto& c : charges) PackRegistry::Global().Add(std::move(c));
            }
        }
        else if (key == "--unlocks") settings.unlocks = std::string(argv[i + 1]) == "1";
        else if (key == "--language") settings.language = argv[i + 1];
        else if (key == "--finish") {
            if (const auto f = dovah::heraldry::FinishNamed(argv[i + 1])) settings.finish = *f;
        }
    }
    ArmsStore             store;
    BannerStore           banners;
    std::random_device    device;
    std::string           armory;  // DHR-19: the armory, in memory for the run
    const RequestContext  context{
        store,
        [&] { return who; },
        [](std::string_view a_actor) { std::cerr << "changed " << a_actor << "\n"; },
        [](std::string_view a_line) { std::cerr << a_line << "\n"; },
        [&] { return static_cast<std::uint32_t>(device()); },
        [&] { return settings; },
        [&](const Settings& a_settings) { settings = a_settings; },
        banners,
        [&](std::string_view a_key) {
            for (const auto& m : party)
                if (m.key == a_key) return Character{ m.name, "nord", "warrior", m.key };
            if (spouse && spouse->key == a_key) return Character{ spouse->name, "nord", "lady", spouse->key };
            if (family)
                for (const auto* list : { &family->spouses, &family->children })
                    for (const auto& m : *list)
                        if (m.key == a_key) return Character{ m.name, "nord", "lady", m.key };
            return Character{ std::string(a_key), "nord", "warrior", std::string(a_key) };
        },
        [&] { return party; },
        [&] { return game; },
        [&] { return armory; },
        [&](const std::string& a_text) { armory = a_text; return true; },
        [&] { return spouse; },
        [&] { return earned; },
        family ? std::function<Family()>([&] { return *family; }) : std::function<Family()>(),
        [&](Grant a_grant) { earned.Answer(a_grant); },  // DHR-20, augmentations
    };
    std::string line;
    while (std::getline(std::cin, line)) {
        const auto call = json::Parse(line);
        std::string reply;
        if (!call) reply = R"({"error":"json"})";
        else if (auto r = HandleRequest((*call)["request"].AsString(), (*call)["payload"].Dump(), context)) reply = std::move(*r);
        else reply = R"({"error":"unknown request"})";
        std::cout << reply << "\n" << std::flush;
    }
    return 0;
}
