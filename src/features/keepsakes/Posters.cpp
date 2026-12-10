#include "pch.h"
#include "Plugin.h"

#include "Posters.h"
#include "GameThread.h"

#include <atomic>
#include <map>
#include <thread>

#include "Bounties.h"
#include "Hub.h"
#include "Saves.h"
#include "Textures.h"
#include "Util.h"
#include "core/Gates.h"
#include "core/Json.h"
#include "core/texture/Parchment.h"

namespace keepsakes::posters
{
    namespace
    {
        constexpr std::uint32_t kRecord = 'PSTA';
        poster::ArtTable        g_arts;  // game thread
        // DKS-39: which save the posters belong to, counted up each time one is forgotten: a portrait inked off the game
        // thread is stored only in the save it was begun in
        std::atomic<std::uint32_t> g_save{ 0 };

        std::string Slot(std::string_view a_hold) { return "poster:" + std::string(a_hold); }

        std::vector<std::uint8_t> ReadFile(const std::filesystem::path& a_path)
        {
            std::ifstream in(a_path, std::ios::binary);
            return { std::istreambuf_iterator<char>(in), {} };
        }

        // the worker's own font cache: only the texture worker draws, so it needs no lock
        const poster::Fonts& FontsFor(const std::string& a_language)
        {
            static std::map<std::string, std::unique_ptr<poster::Fonts>> cache;
            auto& fonts = cache[a_language];
            if (!fonts) {
                fonts = std::make_unique<poster::Fonts>();
                const auto dir = std::filesystem::current_path() / "Data/SKSE/Plugins/DovahHubKeepsakes/fonts";
                const auto [heading, body] = poster::FontFiles(a_language);
                if (!fonts->heading.Load(ReadFile(dir / heading)) || !fonts->body.Load(ReadFile(dir / body)))
                    logger::error("Poster: the {} fonts could not be read from {}", a_language, dir.string());
            }
            return *fonts;
        }

        // the art's texture, in the language shown now (a poster follows the language; its face never changes)
        void Draw(poster::Art& a_art)
        {
            a_art.spec.language = util::Language();
            // DKS-56: whose order it hangs by, and how long it has hung (both left out until the player has seen them)
            if constexpr (gates::kPosterHoldLine) a_art.spec.hold = bounties::HoldName(a_art.hold);
            if constexpr (gates::kPosterWeathering) a_art.spec.weathering = poster::Weathering(util::Now() - a_art.days);
            const auto face = a_art.Face();
            textures::Want(Slot(a_art.hold), poster::Describe(a_art.spec, poster::FaceHash(face)), poster::kWidth, poster::kHeight,
                [spec = a_art.spec, face] { return poster::Draw(spec, FontsFor(spec.language), face); });
        }

        void Store(poster::Art a_art, std::string_view a_source)
        {
            logger::info("Poster: {}: {} for {} gold, {}, face from {}", a_art.hold, bounty::Name(a_art.spec.tier), a_art.spec.reward, a_art.spec.description,
                a_source);
            Draw(g_arts.Put(std::move(a_art)));
        }

        // the face for a new poster: DovahHub's saved portrait of the player, read and inked off the game thread
        void Capture(poster::Art a_art)
        {
            const auto* hub = hub::Api();
            std::string path, kind;
            if (hub && DOVAHHUB_API::HasKeepsakes(hub)) {
                if (const auto json = json::Parse(gamethread::Read("GetPortraitJson", hub->GetPortraitJson("player")))) {
                    path = (*json)["path"].IsString() ? (*json)["path"].AsString() : "";
                    kind = (*json)["kind"].IsString() ? (*json)["kind"].AsString() : "";
                }
            }
            if (path.empty()) {
                const char* why = !hub ? "DovahHub isn't installed" : !DOVAHHUB_API::HasKeepsakes(hub) ? "DovahHub is older than 0.97.0" :
                                                                                                         "DovahHub has no picture of the player yet";
                a_art.portrait = false;
                a_art.SetFace(poster::Silhouette(a_art.spec.seed));
                Store(std::move(a_art), std::string("an ink silhouette (") + why + ")");
                return;
            }
            std::thread([a_art = std::move(a_art), path, kind, save = g_save.load()]() mutable {
                // DKS-39: nothing thrown here may end the game (a picture too big to hold, say): the poster gets a silhouette
                try {
                    std::string source;
                    try {
                        const auto bytes = ReadFile(std::filesystem::path(std::u8string(path.begin(), path.end())));  // DovahHub gives UTF-8
                        const auto photo = texture::DecodePicture(bytes);
                        if (photo) {
                            a_art.portrait = true;
                            a_art.SetFace(poster::InkFace(*photo));
                            source = std::format("DovahHub's {} portrait ({}x{})", kind, photo->width, photo->height);
                        } else {
                            a_art.portrait = false;
                            a_art.SetFace(poster::Silhouette(a_art.spec.seed));
                            source = "an ink silhouette (DovahHub's picture could not be read: " + path + ")";
                        }
                    } catch (const std::exception& e) {
                        a_art.portrait = false;
                        a_art.SetFace(poster::Silhouette(a_art.spec.seed));
                        source = std::string("an ink silhouette (DovahHub's picture could not be inked: ") + e.what() + ")";
                    }
                    gamethread::Run("poster store", [a_art = std::move(a_art), source, save]() mutable {
                        if (save != g_save.load()) {
                            logger::info("Poster: a portrait finished after another save began loading; not stored in this one");
                            return;
                        }
                        Store(std::move(a_art), source);
                    });
                } catch (...) {
                    logger::error("Poster: the portrait could not be made; this poster waits for the next bounty change");
                }
            }).detach();
        }

        void OnBounty(const bounty::Change& a_change)
        {
            if (a_change.to == bounty::Tier::None) return;  // the poster stays as it was; DKS-8 tears it and lets it go
            auto*       player = RE::PlayerCharacter::GetSingleton();
            const auto* base = player ? player->GetActorBase() : nullptr;
            poster::Art art;
            art.hold = a_change.hold;
            art.days = util::Now();
            art.spec.tier = a_change.to;
            art.spec.reward = a_change.total;
            art.spec.description = Description();
            art.spec.epithet = Epithet();
            art.spec.female = base && base->GetSex() == RE::SEX::kFemale;
            art.spec.seed = static_cast<std::uint32_t>(std::hash<std::string>{}(a_change.hold + std::to_string(art.days)));
            Capture(std::move(art));
        }
    }

    std::string Description()
    {
        auto*       player = RE::PlayerCharacter::GetSingleton();
        const auto* base = player ? player->GetActorBase() : nullptr;
        const auto* race = player ? player->GetRace() : nullptr;
        const char* id = race ? race->GetFormEditorID() : nullptr;
        return poster::DescriptionKey(id ? id : "", base && base->GetSex() == RE::SEX::kFemale);
    }

    std::string Epithet()
    {
        // once Dragon Rising is done (MQ104), Whiterun has seen it and the word is out
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* quest = data ? data->LookupForm<RE::TESQuest>(0x02610C, "Skyrim.esm") : nullptr;
        return quest && quest->IsCompleted() ? "The one they call Dragonborn" : "";
    }

    const poster::Art* ArtFor(std::string_view a_hold) { return g_arts.Find(a_hold); }

    std::optional<std::string> Texture(std::string_view a_hold) { return textures::Current(Slot(a_hold)); }

    const poster::Fonts& WorkerFonts(const std::string& a_language) { return FontsFor(a_language); }

    void Age()
    {
        if constexpr (gates::kPosterWeathering) {
            const auto               now = util::Now();
            std::vector<std::string> holds;
            for (const auto& art : g_arts.All())
                if (poster::Weathering(now - art.days) != art.spec.weathering) holds.push_back(art.hold);
            for (const auto& hold : holds)
                if (auto* art = g_arts.Find(hold)) {
                    logger::info("Poster: {} has weathered (step {} of {})", hold, poster::Weathering(now - art->days), poster::kMostWeathered);
                    Draw(*art);
                }
        }
    }

    void Register()
    {
        saves::Register({ kRecord, poster::ArtTable::kVersion, [] { return g_arts.Write(); },
            [](const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version) { return g_arts.Read(a_bytes, a_version); },
            [] {
                ++g_save;
                g_arts.Clear();
                textures::Clear();
            } });
        saves::OnLoaded([] {
            // the files may have gone with another save's cleanup: drawn again from the kept art (the same face)
            for (auto art : g_arts.All()) Draw(g_arts.Put(std::move(art)));
            if (!g_arts.All().empty()) logger::info("Poster: {} poster{} in this save", g_arts.All().size(), g_arts.All().size() == 1 ? "" : "s");
        });
    }

    void Install()
    {
        bounties::OnChange(OnBounty);
        hub::OnSettingsChanged([](const Settings& a_before, const Settings& a_after) {
            if (a_before.Effective() == a_after.Effective()) return;
            for (auto art : g_arts.All()) Draw(g_arts.Put(std::move(art)));
        });
    }
}
