#include "pch.h"
#include "Plugin.h"

#include "HeraldParts.h"

#include <algorithm>
#include <thread>

#include "GameThread.h"
#include "core/Utf8.h"
#include "core/heraldry/Pack.h"

namespace dovah::Herald::detail
{
    // ---- DHR-51: charge packs ------------------------------------------------------------------------------------------
    // Data/SKSE/Plugins/DovahHeraldry/Charges/<pack>/*.svg (and the pack's pack.json), read once on a worker at
    // kDataLoaded, before the page can ask. Packs and files in name order; past the limits, the rest is skipped and said.
    // DHR-89: every name from a path as UTF-8 (PathText), never the system's code page, which throws on a character it
    // lacks and garbles an accented one
    namespace
    {
        std::filesystem::path PacksFolder() { return std::filesystem::current_path() / "Data/SKSE/Plugins/DovahHeraldry/Charges"; }

        std::string ReadText(const std::filesystem::path& a_path, std::size_t a_max)
        {
            std::error_code ec;
            const auto      size = std::filesystem::file_size(a_path, ec);
            if (ec || size > a_max) return {};
            std::ifstream file(a_path, std::ios::binary);
            return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        }

        // a file's name as the Herald tab first shows it: the stem, its dashes and underscores as spaces
        std::string Shown(const std::filesystem::path& a_file)
        {
            auto text = PathText(a_file.stem());
            std::ranges::replace(text, '-', ' ');
            std::ranges::replace(text, '_', ' ');
            return Utf8Prefix(text, 48);
        }

        void ReadPacks()
        {
            std::error_code ec;
            const auto      root = PacksFolder();
            if (!std::filesystem::is_directory(root, ec)) {
                logger::info("packs: no Charges folder ({}); no charge packs", PathText(root));
                return;
            }
            std::vector<std::filesystem::path> packs;
            for (const auto& entry : std::filesystem::directory_iterator(root, ec))
                if (entry.is_directory(ec)) packs.push_back(entry.path());
            std::ranges::sort(packs);
            std::size_t total = 0, read = 0;
            for (const auto& folder : packs) {
                if (++read > heraldry::PackLimits::kMaxPacks) {
                    logger::warn("packs: over {} packs; {} and those after it are left out", heraldry::PackLimits::kMaxPacks, PathText(folder.filename()));
                    break;
                }
                const auto pack = heraldry::PackSlug(PathText(folder.filename()));
                if (pack.empty()) {
                    logger::warn("packs: the folder {} has no letters or digits to name it by; left out", PathText(folder.filename()));
                    continue;
                }
                std::vector<std::filesystem::path> files;
                for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
                    auto ext = PathText(entry.path().extension());
                    std::ranges::transform(ext, ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                    if (entry.is_regular_file(ec) && ext == ".svg") files.push_back(entry.path());
                }
                std::ranges::sort(files);
                std::vector<heraldry::PackCharge> charges;
                std::vector<std::string>          skipped;
                for (const auto& file : files) {
                    const auto name = PathText(file.filename());
                    if (charges.size() >= heraldry::PackLimits::kMaxCharges) {
                        skipped.push_back(name + " (over " + std::to_string(heraldry::PackLimits::kMaxCharges) + " charges)");
                        continue;
                    }
                    const auto text = ReadText(file, heraldry::PackLimits::kMaxBytes);
                    if (text.empty()) {
                        skipped.push_back(name + " (empty, or over 64 KB)");
                        continue;
                    }
                    auto r = heraldry::ReadChargeSvg(text);
                    if (r.parts.empty()) {
                        skipped.push_back(name + " (" + r.why + ")");
                        continue;
                    }
                    if (!r.skipped.empty()) {
                        std::string list;
                        for (const auto& s : r.skipped) list += (list.empty() ? "" : ", ") + s;
                        logger::info("packs: {}/{}: left out {}", pack, name, list);
                    }
                    heraldry::PackCharge c;
                    c.pack = pack;
                    c.name = heraldry::PackSlug(PathText(file.stem()));
                    if (c.name.empty() || std::ranges::any_of(charges, [&](const heraldry::PackCharge& o) { return o.name == c.name; })) {
                        skipped.push_back(name + " (its name is empty, or another file's)");
                        continue;
                    }
                    c.labels["en"] = Shown(file);
                    c.english = c.name;
                    std::ranges::replace(c.english, '-', ' ');
                    c.parts = std::move(r.parts);
                    c.armed = std::ranges::any_of(c.parts, [](const heraldry::PackPart& p) { return p.kind == heraldry::PackPartKind::Armed; });
                    c.langued = std::ranges::any_of(c.parts, [](const heraldry::PackPart& p) { return p.kind == heraldry::PackPartKind::Langued; });
                    charges.push_back(std::move(c));
                }
                if (const auto names = ReadText(folder / "pack.json", 256 * 1024); !names.empty()) heraldry::ApplyPackNames(charges, names);
                for (auto& c : charges) heraldry::PackRegistry::Global().Add(std::move(c));
                total += charges.size();
                std::string left;
                for (const auto& s : skipped) left += (left.empty() ? "" : "; ") + s;
                logger::info("packs: {}: {} charges{}", pack, charges.size(), left.empty() ? std::string() : ", skipped: " + left);
            }
            logger::info("packs: {} charges from {} packs", total, (std::min)(read, heraldry::PackLimits::kMaxPacks));
            // DHR-89: a save loaded before the packs were read drew its textures with the stand-in: draw them again (the
            // player's, and every follower's shown), now that the charges are there
            if (total)
                GameThread::Defer("charge packs read", [] {
                    RefreshTexture();
                    for (const auto& key : g_texActors) RefreshFollower(key);
                });
        }
    }

    void InstallPacks()
    {
        std::thread([] {
            try {
                ReadPacks();
            } catch (const std::exception& e) {
                logger::error("packs: reading the packs stopped: {}", e.what());
            }
        }).detach();
    }
}
