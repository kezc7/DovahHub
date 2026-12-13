#include "pch.h"
#include "Plugin.h"

#include "Timer.h"  // DHUB-217: DovahHub's one timer thread (src/Timer.h)
#include "PageFolders.h"  // DHUB-239: where kept posters' pictures go (src/PageFolders.h)

#include "PosterWalls.h"
#include "GameThread.h"

#include <chrono>
#include <set>
#include <thread>

#include "Bounties.h"
#include "Dress.h"
#include "Hub.h"
#include "Placement.h"
#include "Posters.h"
#include "Reading.h"
#include "Records.h"
#include "Saves.h"
#include "SelfTest.h"
#include "Textures.h"
#include "Trophies.h"
#include "Util.h"
#include "core/Forms.h"
#include "core/GameDate.h"
#include "core/Localization.h"
#include "core/Spots.h"
#include "core/Wall.h"
#include "core/texture/Parchment.h"
#include "core/texture/Text.h"

namespace keepsakes::posterwalls
{
    namespace
    {
        constexpr std::uint32_t kStates = 'PSTW';
        constexpr std::uint32_t kKeepsakes = 'PSTK';
        constexpr float         kNear = 7000.0f;     // places within this of the player are kept up to date
        constexpr std::int32_t  kVandalism = 25;     // the fine for tearing one down in a guard's sight
        constexpr std::string_view kFace = "PosterFace";

        std::vector<spots::Spot> g_spots;             // from the files, at data load
        spots::Table             g_states;            // game thread
        spots::Keepsakes         g_keepsakes;         // game thread
        std::atomic<bool>        g_ready{ false };

        std::filesystem::path Folder() { return std::filesystem::current_path() / "Data/SKSE/Plugins/DovahHubKeepsakes"; }
        // DHUB-239: SKSE/Plugins/DovahHub/pictures/keepsakes, not the page folder; the tab gets each through DovahHub's
        // picture request as keepsakes/<file>. Older ones are moved there at start (TabSwitches' MovePicturesOutOfPageFolder).
        std::filesystem::path MadeFolder() { return DovahHub::PageFolders::GetKeptPosterDirectory(); }

        std::string ReadText(const std::filesystem::path& a_path)
        {
            std::ifstream in(a_path, std::ios::binary);
            return { std::istreambuf_iterator<char>(in), {} };
        }

        void LoadSpots()
        {
            g_spots.clear();
            for (const auto* name : { "PosterSpots.json", "PosterSpots-marked.json", "PosterSpots-found.json" }) {
                const auto path = Folder() / name;
                if (!std::filesystem::exists(path)) continue;
                std::string why;
                auto        list = spots::Parse(ReadText(path), &why);
                if (!why.empty()) logger::warn("Posters: {} was not read: {}", path.string(), why);
                logger::info("Posters: {} spot{} from {}", list.size(), list.size() == 1 ? "" : "s", name);
                g_spots.insert(g_spots.end(), list.begin(), list.end());
            }
        }

        const spots::Spot* SpotByNumber(std::uint32_t a_number)
        {
            const auto it = std::ranges::find_if(g_spots, [&](const spots::Spot& s) { return s.Number() == a_number; });
            return it == g_spots.end() ? nullptr : &*it;
        }

        RE::TESObjectREFR* RefOf(const spots::State& a_state)
        {
            const auto* placed = a_state.placed ? saves::Placed().Find(a_state.placed) : nullptr;
            return placed ? RE::TESForm::LookupByID<RE::TESObjectREFR>(placed->ref) : nullptr;
        }

        void DressRef(RE::TESObjectREFR* a_ref, std::string_view a_hold)
        {
            if (!a_ref || !a_ref->Get3D()) return;
            const auto path = posters::Texture(a_hold);
            if (!path) return;  // still being drawn; dressed when it's ready
            const auto result = dress::Dress(a_ref->Get3D(), kFace, *path);
            if (result != "already") logger::info("Posters: {:08X} ({}) {}: {}", a_ref->GetFormID(), a_hold, result, *path);
        }

        // the anchor for placing at a spot: its door (a starter spot), or any reference of a loaded interior (marked)
        RE::TESObjectREFR* Anchor(const spots::Spot& a_spot)
        {
            if (!a_spot.door.empty())
                if (auto* door = util::FromKey(a_spot.door) ? util::FromKey(a_spot.door)->As<RE::TESObjectREFR>() : nullptr; door && door->Is3DLoaded()) return door;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return nullptr;
            // a spot in the player's own cell or worldspace: placed from the player and moved there
            if (!a_spot.cell.empty()) return util::FormKey(player->GetParentCell()) == a_spot.cell ? player : nullptr;
            return util::FormKey(player->GetWorldspace()) == a_spot.world ? player : nullptr;
        }

        // the cell the spot's wall is in, loaded, for the raycast
        RE::TESObjectCELL* LoadedCell(const spots::Spot& a_spot)
        {
            if (!a_spot.cell.empty()) {
                auto* cell = util::FromKey(a_spot.cell) ? util::FromKey(a_spot.cell)->As<RE::TESObjectCELL>() : nullptr;
                return cell && cell->IsAttached() ? cell : nullptr;
            }
            auto* tes = RE::TES::GetSingleton();
            auto* cell = tes ? tes->GetCell(RE::NiPoint3{ a_spot.x, a_spot.y, a_spot.z }) : nullptr;
            return cell && cell->IsAttached() ? cell : nullptr;
        }

        // an approx spot (a door): the wall beside it, left of the door, else right, found by a ray across the door's line
        std::optional<wall::Placement> BesideDoor(const spots::Spot& a_spot, RE::TESObjectCELL* a_cell)
        {
            return WallBesideDoor(a_spot, a_cell, -1.0f, { 150.0f, 210.0f });
        }

        std::string HoldName(std::string_view a_hold) { return bounties::HoldName(a_hold); }

        // ---- DKS-57: a kept poster hung at home ----------------------------------------------------------------

        std::string KeptSlot(std::uint32_t a_book) { return std::format("kept:{}", a_book); }

        RE::TESObjectREFR* KeptRef(const spots::Keepsake& a_kept)
        {
            const auto* placed = a_kept.placed ? saves::Placed().Find(a_kept.placed) : nullptr;
            return placed ? RE::TESForm::LookupByID<RE::TESObjectREFR>(placed->ref) : nullptr;
        }

        // its texture: the picture the tab shows (the poster as it was torn down), made into the poster's texture
        void DressKept(const spots::Keepsake& a_kept)
        {
            auto* ref = KeptRef(a_kept);
            if (!ref || !ref->Get3D()) return;
            const auto file = MadeFolder() / a_kept.picture;
            textures::Want(KeptSlot(a_kept.book), "kept poster v1|" + a_kept.picture, poster::kWidth, poster::kHeight, [file] {
                std::ifstream             in(file, std::ios::binary);
                std::vector<std::uint8_t> bytes{ std::istreambuf_iterator<char>(in), {} };
                if (const auto picture = texture::DecodePicture(bytes); picture && picture->width == poster::kWidth && picture->height == poster::kHeight)
                    return *picture;
                return texture::Parchment(poster::kWidth, poster::kHeight, { .seed = 3, .nailHoles = true });  // the picture is gone: a blank sheet
            });
            const auto path = textures::Current(KeptSlot(a_kept.book));
            if (!path) return;  // still being drawn; dressed when it's ready
            if (const auto result = dress::Dress(ref->Get3D(), "PosterFace", *path); result != "already")
                logger::info("Posters: kept poster {} at home {}: {}", a_kept.book, result, *path);
        }

        void TakeDownKept(spots::Keepsake& a_kept, std::string_view a_why)
        {
            if (auto* ref = KeptRef(a_kept)) placement::Remove(ref, std::format("kept poster {} ({})", a_kept.book, a_why));
            saves::Placed().Remove(a_kept.placed);
            textures::Forget(KeptSlot(a_kept.book));
            logger::info("Posters: kept poster {} taken down from {} ({})", a_kept.book, a_kept.home, a_why);
            a_kept.placed = 0;
            a_kept.home.clear();
        }

        // from the tab: close DovahHub and let the player aim at a wall of a home they own
        std::optional<std::string> BeginHangKept(std::uint32_t a_book)
        {
            if (!g_keepsakes.ForBook(a_book)) return std::nullopt;
            const auto home = trophies::OwnedHomeHere();
            if (!home) {
                util::Notify("Kept posters are hung in a home you own. Go home first.");
                return std::string(R"({"message":"home"})");
            }
            auto* base = records::Form(forms::kPoster) ? records::Form(forms::kPoster)->As<RE::TESBoundObject>() : nullptr;
            if (!base) return std::nullopt;
            if (const auto* hub = hub::Api(); hub && DOVAHHUB_API::Has095(hub) && hub->IsOpen()) hub->Close();
            placement::Session session;
            session.preview = base;
            session.what = std::format("kept poster {}", a_book);
            session.rules.minAbove = 100.0f;
            session.rules.maxAbove = 200.0f;
            session.rules.halfWidth = 16.0f;   // the sheet's 32 x 44 (keepsake_models.py)
            session.rules.halfHeight = 22.0f;
            session.confirm = [a_book, base, home = *home](const wall::Placement& a_where) {
                auto* kept = g_keepsakes.ForBook(a_book);
                if (!kept) return;
                if (kept->placed) TakeDownKept(*kept, "moved");
                auto* ref = placement::Place(base, a_where, std::format("kept poster {}", a_book));
                if (!ref) {
                    util::Notify("The poster couldn't be hung here.");
                    hub::Refresh();
                    return;
                }
                const auto pos = ref->GetPosition();
                kept->placed = saves::Placed().Add({ .kind = cosave::Kind::KeptPoster, .ref = ref->GetFormID(), .owner = a_book,
                    .cell = util::FormKey(ref->GetParentCell()), .x = pos.x, .y = pos.y, .z = pos.z, .heading = ref->GetAngleZ() });
                kept->home = home.first;
                logger::info("Posters: kept poster {} ({}) hung in {}", a_book, kept->hold, kept->home);
                gamethread::Later("kept poster dress", [a_book] {
                    if (const auto* again = g_keepsakes.ForBook(a_book)) DressKept(*again);
                });
                hub::Refresh();
            };
            if (!placement::Begin(std::move(session))) return std::string(R"({"message":"busy"})");
            return std::string("{}");
        }

        // ---- DKS-61: inns a city mod added or moved, found from their doors ---------------------------------------

        // the hold a location lies in ("" for none of the nine)
        std::string HoldOfLocation(const RE::BGSLocation* a_location)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!data) return {};
            for (auto* up = a_location; up; up = up->parentLoc)
                for (const auto& hold : bounties::Holds())
                    if (up->GetFormID() == data->LookupFormID(hold.location, "Skyrim.esm")) return std::string(hold.key);
            return {};
        }

        std::set<std::string> g_searched;  // exterior cells already searched this session (game thread)

        // outside, the load doors near the player that lead into an inn (LocTypeInn): the first in a hold with no inn
        // spot becomes one, anchored on its door like the shipped ones, and is kept in PosterSpots-found.json
        void FindInns()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player ? player->GetParentCell() : nullptr;
            auto* tes = RE::TES::GetSingleton();
            if (!cell || !tes || cell->IsInteriorCell() || !g_searched.insert(util::FormKey(cell)).second) return;
            std::vector<spots::Spot> found;
            tes->ForEachReferenceInRange(player, 4000.0f, [&](RE::TESObjectREFR* a_ref) {
                const auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
                if (!base || !base->Is(RE::FormType::Door)) return RE::BSContainer::ForEachResult::kContinue;
                const auto* teleport = a_ref->extraList.GetByType<RE::ExtraTeleport>();
                const auto  linked = teleport && teleport->teleportData ? teleport->teleportData->linkedDoor.get() : RE::NiPointer<RE::TESObjectREFR>();
                auto*       inside = linked ? linked->GetParentCell() : nullptr;
                auto*       location = inside ? inside->GetLocation() : nullptr;
                if (!location || !location->HasKeywordString("LocTypeInn")) return RE::BSContainer::ForEachResult::kContinue;
                const auto hold = HoldOfLocation(location);
                if (hold.empty() || spots::HasInnSpot(g_spots, hold) || spots::HasInnSpot(found, hold)) return RE::BSContainer::ForEachResult::kContinue;
                spots::Spot spot;
                spot.hold = hold;
                spot.kind = "inn";
                spot.world = util::FormKey(player->GetWorldspace());
                spot.door = util::FormKey(a_ref);
                const auto at = a_ref->GetPosition();
                spot.x = at.x, spot.y = at.y, spot.z = at.z;
                spot.heading = a_ref->GetAngleZ() * 57.29578f;
                spot.approx = true;
                found.push_back(std::move(spot));
                return RE::BSContainer::ForEachResult::kContinue;
            });
            for (auto& spot : found) {
                const auto path = Folder() / "PosterSpots-found.json";
                std::error_code ec;
                std::filesystem::create_directories(path.parent_path(), ec);
                const auto text = spots::AppendFound(ReadText(path), spot);
                std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
                logger::info("Posters: {} had no inn spot; found the inn behind door {} at ({:.0f}, {:.0f}), kept in {}", spot.hold, spot.door, spot.x, spot.y,
                    path.string());
                g_spots.push_back(std::move(spot));
            }
        }

        void StoryPostersUp(const std::string& a_hold, const poster::Art& a_art)
        {
            const auto* hub = hub::Api();
            if (!hub || !hub::Module() || !DOVAHHUB_API::Has095(hub)) return;
            if (selftest::Running()) {
                logger::info("Posters: no story event for {} (the self-test's bounty)", a_hold);
                return;
            }
            auto e = json::Value::Obj();
            e.Set("key", json::Value::Str(std::format("posters:{}:{:.2f}", a_hold, a_art.days)));
            e.Set("kind", json::Value::Str("note"));
            e.Set("subject", json::Value::Str(HoldName(a_hold)));
            e.Set("text", json::Value::Str(Format("My face went up on the walls of {0}: {1} gold.", util::Language(),
                { HoldName(a_hold), poster::Gold(a_art.spec.reward, util::Language()) })));
            e.Set("date", json::Value::Num(a_art.days));
            const auto result = hub->AddStoryEvent(hub::Module(), e.Dump().c_str());
            logger::info("Posters: story \"posters went up in {}\": {}", a_hold, static_cast<int>(result));
        }

        // one place brought to what it should show
        void Converge(const spots::Spot& a_spot, std::string_view a_why)
        {
            auto&      state = g_states.Get(a_spot.Number());
            const auto now = util::Now();
            const auto* hold = bounties::Table().Find(a_spot.hold);
            const auto  tier = hold ? hold->tier : bounty::Tier::None;
            const auto* art = posters::ArtFor(a_spot.hold);
            auto*       ref = RefOf(state);
            if (!ref && state.shown != spots::Show::Nothing) {
                state.shown = spots::Show::Nothing;  // gone from the world (another mod, the console)
                state.placed = 0;
            }
            const auto want = spots::Want(hub::Current().posters, tier, art != nullptr, state, now);
            if (want == state.shown) {
                if (ref) DressRef(ref, a_spot.hold);
                return;
            }
            auto* cell = LoadedCell(a_spot);
            if (!cell) return;  // not loaded yet: brought up to date when it is
            if (ref) {
                placement::Remove(ref, state.shown == spots::Show::Poster ? "poster" : "torn poster");
                saves::Placed().Remove(state.placed);
                state.placed = 0;
                state.shown = spots::Show::Nothing;
            }
            if (want == spots::Show::Nothing) return;
            if (!state.refined) {
                std::optional<wall::Placement> where;
                if (a_spot.approx) where = BesideDoor(a_spot, cell);
                else where = wall::Placement{ { a_spot.x, a_spot.y, a_spot.z }, a_spot.heading * 0.0174533f };
                if (!where) {
                    state.unusable = true;
                    logger::warn("Posters: {} {} spot at ({:.0f}, {:.0f}): no wall found beside the door; skipped until the next load", a_spot.hold, a_spot.kind,
                        a_spot.x, a_spot.y);
                    return;
                }
                state.refined = true;
                state.x = where->position.x, state.y = where->position.y, state.z = where->position.z, state.heading = where->heading;
            }
            const auto  local = want == spots::Show::Poster ? forms::kPoster : forms::kPosterTorn;
            auto*       base = records::Form(local) ? records::Form(local)->As<RE::TESBoundObject>() : nullptr;
            auto* anchor = Anchor(a_spot);
            const auto what = std::format("{} {} for {}", want == spots::Show::Poster ? "poster" : "torn poster", a_spot.kind, a_spot.hold);
            auto* placed = placement::PlaceIn(base, anchor, { { state.x, state.y, state.z }, state.heading }, what);
            if (!placed) return;
            state.placed = saves::Placed().Add({ .kind = want == spots::Show::Poster ? cosave::Kind::Poster : cosave::Kind::PosterTorn,
                .ref = placed->GetFormID(), .owner = a_spot.Number(), .cell = util::FormKey(placed->GetParentCell()), .x = state.x, .y = state.y,
                .z = state.z, .heading = state.heading });
            const bool first = want == spots::Show::Poster &&
                               std::ranges::none_of(g_states.All(), [&](const spots::State& s) {
                                   const auto* other = SpotByNumber(s.spot);
                                   return &s != &state && other && other->hold == a_spot.hold && s.shown == spots::Show::Poster;
                               });
            state.shown = want;
            logger::info("Posters: {} now shows a {} ({})", a_spot.Id(), want == spots::Show::Poster ? "poster" : "torn poster", a_why);
            if (first && art) StoryPostersUp(a_spot.hold, *art);
            DressRef(placed, a_spot.hold);
        }

        bool SeenByGuard()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!player || !lists) return false;
            for (const auto& handle : lists->highActorHandles) {
                auto actor = handle.get();
                if (!actor || actor->IsDead() || !actor->IsGuard() || actor->GetPosition().GetDistance(player->GetPosition()) > 2048.0f) continue;
                bool unused = false;
                if (actor->HasLineOfSight(player, unused)) return true;
            }
            return false;
        }

        // the poster drawn again as a PNG for the tab, off the game thread, with its own fonts
        void WritePicture(const poster::Art& a_art, const std::string& a_file)
        {
            std::thread([spec = a_art.spec, face = a_art.Face(), path = MadeFolder() / a_file] {
                // DKS-39: nothing thrown here may end the game; the tab then shows the keepsake without its picture
                try {
                    poster::Fonts fonts;
                    const auto    dir = std::filesystem::current_path() / "Data/SKSE/Plugins/DovahHubKeepsakes/fonts";
                    const auto [heading, body] = poster::FontFiles(spec.language);
                    const auto read = [](const std::filesystem::path& p) {
                        std::ifstream in(p, std::ios::binary);
                        return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(in), {});
                    };
                    fonts.heading.Load(read(dir / heading));
                    fonts.body.Load(read(dir / body));
                    const auto png = texture::EncodePng(poster::Draw(spec, fonts, face));
                    std::error_code ec;
                    std::filesystem::create_directories(path.parent_path(), ec);
                    // DKS-51: written beside it and renamed, so the tab never reads half a file, then the tab is drawn
                    // again (it was drawn when the poster came down, before the picture existed)
                    const auto tmp = std::filesystem::path(path.string() + ".tmp");
                    {
                        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                        out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
                        if (!out) throw std::runtime_error("the file couldn't be written");
                    }
                    std::filesystem::rename(tmp, path, ec);
                    if (ec) throw std::runtime_error(ec.message());
                    logger::info("Posters: keepsake picture {} ({} KB)", path.string(), png.size() / 1024);
                    gamethread::Run("poster picture", [] { hub::Refresh(); });
                } catch (const std::exception& e) {
                    logger::error("Posters: keepsake picture {} could not be drawn ({})", path.string(), e.what());
                } catch (...) {
                    logger::error("Posters: keepsake picture {} could not be drawn", path.string());
                }
            }).detach();
        }

        bool PlayerFemale()
        {
            auto*       player = RE::PlayerCharacter::GetSingleton();
            const auto* base = player ? player->GetActorBase() : nullptr;
            return base && base->GetSex() == RE::SEX::kFemale;
        }

        std::vector<std::uint32_t> BooksHeld()
        {
            std::vector<std::uint32_t> held;
            auto*                      player = RE::PlayerCharacter::GetSingleton();
            if (!player) return held;
            for (const auto& [object, count] : player->GetInventoryCounts()) {
                const auto* file = object && count > 0 ? object->GetFile(0) : nullptr;
                if (!file || file->GetFilename() != forms::kPlugin) continue;
                const auto local = object->GetFormID() & 0xFFF;
                if (local >= forms::kPosterKeepsakeFirst && local < forms::kPosterKeepsakeFirst + forms::kPosterKeepsakeCount)
                    held.push_back(local - forms::kPosterKeepsakeFirst);
            }
            return held;
        }

        void TearDown(RE::TESObjectREFR* a_ref)
        {
            const auto* placed = saves::Placed().FindRef(a_ref->GetFormID());
            // DKS-57: a kept poster hanging at home isn't torn down again: it opens its card
            if (placed && placed->kind == cosave::Kind::KeptPoster) {
                hub::Open("posters", std::format("keepsake:{}", placed->owner));
                return;
            }
            const auto* spot = placed ? SpotByNumber(placed->owner) : nullptr;
            if (!placed || !spot) {
                logger::warn("Posters: {:08X} isn't one of ours any more; removed", a_ref->GetFormID());
                placement::Remove(a_ref, "stray poster");
                return;
            }
            auto&       state = g_states.Get(spot->Number());
            const auto  now = util::Now();
            // DKS-51: the torn remains of a cleared bounty come away in the hand: nothing to keep, no Library entry, no
            // story; the place stays bare as it would once the day was up
            if (placed->kind == cosave::Kind::PosterTorn) {
                placement::Remove(a_ref, "torn poster (pulled off by the player)");
                saves::Placed().Remove(state.placed);
                state.placed = 0;
                state.shown = spots::Show::Nothing;
                state.tornSince = -1;
                logger::info("Posters: torn remains pulled off in {}; nothing kept", spot->hold);
                return;
            }
            const auto* hold = bounties::Table().Find(spot->hold);
            const bool  wanted = hold && hold->tier != bounty::Tier::None;
            if (wanted && SeenByGuard()) {
                auto* data = RE::TESDataHandler::GetSingleton();
                if (const auto* info = bounties::Info(spot->hold))
                    if (auto* faction = data ? data->LookupForm<RE::TESFaction>(info->faction, "Skyrim.esm") : nullptr) faction->ModCrimeGold(kVandalism, false);
                util::Notify("A guard saw you tear it down.");
                logger::info("Posters: torn down in {} in a guard's sight: +{} bounty", spot->hold, kVandalism);
            }
            placement::Remove(a_ref, "poster (torn down by the player)");
            saves::Placed().Remove(state.placed);
            state.placed = 0;
            state.shown = spots::Show::Nothing;
            state.emptyUntil = now + spots::kTornDownDays;

            const auto* art = posters::ArtFor(spot->hold);
            // DKS-57: a book whose poster hangs at home is in use too
            auto inUse = BooksHeld();
            for (const auto hung : g_keepsakes.Hung()) inUse.push_back(hung);
            const auto  book = g_keepsakes.FreeBook(forms::kPosterKeepsakeCount, inUse);
            auto*       form = book ? records::Form(forms::kPosterKeepsakeFirst + *book) : nullptr;
            auto*       player = RE::PlayerCharacter::GetSingleton();
            if (!art || !form || !player) {
                logger::warn("Posters: no keepsake given ({})", !art ? "no art" : !book ? "every keepsake book is in your pack" : "no form");
                return;
            }
            const auto picture = std::format("poster-{}-{}.png", *book, static_cast<std::uint64_t>(now * 1000));
            g_keepsakes.Put({ *book, spot->hold, art->spec.tier, art->spec.reward, art->days, now, picture });
            WritePicture(*art, picture);
            player->AddObjectToContainer(form->As<RE::TESBoundObject>(), nullptr, 1, nullptr);
            logger::info("Posters: keepsake book {} given ({} {})", *book, spot->hold, bounty::Name(art->spec.tier));
            if (const auto* hub = hub::Api(); hub && hub::Module()) {
                const auto title = Format("Wanted poster from {0}", util::Language(), { HoldName(spot->hold) });
                if (DOVAHHUB_API::HasKeepsakes(hub)) {
                    auto entry = json::Value::Obj();
                    entry.Set("key", json::Value::Str(std::format("poster:{}", *book)));
                    entry.Set("title", json::Value::Str(title));
                    entry.Set("kind", json::Value::Str("poster"));
                    entry.Set("days", json::Value::Num(now));
                    logger::info("Posters: Library entry: {}", static_cast<int>(hub->AddLibraryEntry(hub::Module(), entry.Dump().c_str())));
                }
                if (DOVAHHUB_API::Has095(hub)) {
                    auto e = json::Value::Obj();
                    e.Set("key", json::Value::Str(std::format("poster:torn:{}:{:.2f}", spot->hold, now)));
                    e.Set("kind", json::Value::Str("note"));
                    e.Set("subject", json::Value::Str(title));
                    e.Set("text", json::Value::Str(Format("I tore a wanted poster with my face off a wall in {0}.", util::Language(), { HoldName(spot->hold) })));
                    logger::info("Posters: story \"tore one down\": {}", static_cast<int>(hub->AddStoryEvent(hub::Module(), e.Dump().c_str())));
                }
            }
            hub::Refresh();
        }

        std::string DateWords(double a_days)
        {
            auto* calendar = RE::Calendar::GetSingleton();
            if (!calendar) return {};
            const gamedate::Date now{ static_cast<int>(calendar->GetYear()), static_cast<int>(calendar->GetMonth()), static_cast<int>(calendar->GetDay()) };
            return gamedate::Words(gamedate::At(a_days, now, calendar->GetDaysPassed()), util::Language());
        }

        json::Value Items()
        {
            const auto lang = util::Language();
            auto       items = json::Value::Arr();
            for (const auto& hold : bounties::Table().Holds()) {
                if (hold.tier == bounty::Tier::None) continue;
                const auto* art = posters::ArtFor(hold.key);
                auto        item = json::Value::Obj();
                item.Set("id", json::Value::Str("hold:" + hold.key));
                item.Set("title", json::Value::Str(Format("Bounty in {0}", lang, { HoldName(hold.key) })));
                item.Set("meta", json::Value::Str(Format("Reward: {0} gold", lang, { poster::Gold(hold.total(), lang) })));
                auto lines = json::Value::Arr();
                lines.Push(json::Value::Str(std::string(Translate(bounty::Heading(hold.tier, art && art->spec.female), lang))));
                lines.Push(json::Value::Str(Format("Since the {0}", lang, { DateWords(hold.since) })));
                std::size_t up = 0;
                for (const auto& s : g_spots)
                    if (s.hold == hold.key)
                        if (const auto* st = g_states.Find(s.Number()); st && st->shown == spots::Show::Poster) ++up;
                lines.Push(json::Value::Str(Format("Posters on its walls: {0}", lang, { std::to_string(up) })));
                item.Set("lines", std::move(lines));
                items.Push(std::move(item));
            }
            for (const auto& k : g_keepsakes.All()) {
                auto item = json::Value::Obj();
                item.Set("id", json::Value::Str(std::format("keepsake:{}", k.book)));
                item.Set("title", json::Value::Str(Format("Wanted poster from {0}", lang, { HoldName(k.hold) })));
                item.Set("meta", json::Value::Str(Format("Torn down on the {0}", lang, { DateWords(k.takenDays) })));
                auto lines = json::Value::Arr();
                // DKS-51: a kept poster is always the player's: its heading agrees with the player
                lines.Push(json::Value::Str(std::string(Translate(bounty::Heading(k.tier, PlayerFemale()), lang))));
                lines.Push(json::Value::Str(Format("Reward: {0} gold", lang, { poster::Gold(k.reward, lang) })));
                if (k.placed) lines.Push(json::Value::Str(Format("Hanging in {0}", lang, { k.home })));
                item.Set("lines", std::move(lines));
                item.Set("picture", json::Value::Str("keepsakes/" + k.picture));  // DHUB-239: for DovahHub's picture request
                // DKS-57: hung at home, moved, or taken down again (it stays in the pack either way)
                auto       actions = json::Value::Arr();
                const auto action = [&](std::string_view a_label, std::string_view a_request, bool a_danger) {
                    auto a = json::Value::Obj();
                    a.Set("label", json::Value::Str(std::string(Translate(a_label, lang))));
                    a.Set("request", json::Value::Str(std::string(a_request)));
                    auto payload = json::Value::Obj();
                    payload.Set("book", json::Value::Num(k.book));
                    a.Set("payload", std::move(payload));
                    a.Set("danger", json::Value::Boolean(a_danger));
                    if (a_danger) {
                        auto confirm = json::Value::Obj();
                        confirm.Set("text", json::Value::Str(std::string(Translate("Take the poster down from the wall?", lang))));
                        confirm.Set("yes", json::Value::Str(std::string(Translate(a_label, lang))));
                        confirm.Set("no", json::Value::Str(std::string(Translate("Keep it", lang))));
                        a.Set("confirm", std::move(confirm));
                    }
                    actions.Push(std::move(a));
                };
                if (k.placed) {
                    action("Move", "posterHang", false);
                    action("Take down", "posterTakeDown", true);
                } else {
                    action("Hang it at home", "posterHang", false);
                }
                item.Set("actions", std::move(actions));
                items.Push(std::move(item));
            }
            return items;
        }

        void OnBounty(const bounty::Change& a_change)
        {
            for (const auto& s : g_spots) {
                if (s.hold != a_change.hold) continue;
                auto& state = g_states.Get(s.Number());
                if (a_change.to == bounty::Tier::None) {
                    if (state.shown == spots::Show::Poster || state.placed) state.tornSince = util::Now();  // torn for a day
                } else {
                    state.tornSince = -1;
                }
            }
            Update("a bounty changed");
        }

        struct Sinks final : RE::BSTEventSink<RE::TESCellFullyLoadedEvent>, RE::BSTEventSink<RE::TESObjectLoadedEvent>
        {
            // DKS-39: both hand over to the pump before anything is read or placed (the placed table, the spots and the
            // posters' states are the game thread's)
            RE::BSEventNotifyControl ProcessEvent(const RE::TESCellFullyLoadedEvent*, RE::BSTEventSource<RE::TESCellFullyLoadedEvent>*) override
            {
                gamethread::Run("posters cell", [] { Update("a cell loaded"); });
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
            {
                // what we place is made in the game, so its form ID is FF......: nothing else is handed over
                if (!a_event || !a_event->loaded || !cosave::IsMadeRef(a_event->formID)) return RE::BSEventNotifyControl::kContinue;
                gamethread::Run("poster loaded", [id = a_event->formID] {
                    const auto* placed = saves::Placed().FindRef(id);
                    // DKS-57: a kept poster at home takes its own picture
                    if (placed && placed->kind == cosave::Kind::KeptPoster) {
                        gamethread::Later("kept poster dress", [book = placed->owner] {
                            if (const auto* kept = g_keepsakes.ForBook(book)) DressKept(*kept);
                        });
                        return;
                    }
                    if (!placed || (placed->kind != cosave::Kind::Poster && placed->kind != cosave::Kind::PosterTorn)) return;
                    const auto* spot = SpotByNumber(placed->owner);
                    if (!spot) return;
                    // its 3D is attached a moment after the event
                    gamethread::Later("poster dress", [id, hold = spot->hold] { DressRef(RE::TESForm::LookupByID<RE::TESObjectREFR>(id), hold); });
                });
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // DHUB-217: one beat of DovahHub's shared timer (src/Timer.h, DHUB-193), in place of a sleeping thread of its own
        void Timer()
        {
            if (g_ready) gamethread::Run("posters", [] { Update("timer"); });
        }
    }

    void Update(std::string_view a_why)
    {
        if (!g_ready || !records::Ready()) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->GetParentCell()) return;
        posters::Age();
        FindInns();
        for (const auto& kept : g_keepsakes.All())  // DKS-57: dressed once their picture is drawn
            if (kept.placed) DressKept(kept);
        const auto world = util::FormKey(player->GetWorldspace());
        const auto cell = util::FormKey(player->GetParentCell());
        const auto here = player->GetPosition();
        for (const auto& spot : g_spots) {
            const bool same = spot.cell.empty() ? (!world.empty() && spot.world == world) : spot.cell == cell;
            if (!same || RE::NiPoint3{ spot.x, spot.y, spot.z }.GetDistance(here) > kNear) continue;
            Converge(spot, a_why);
        }
    }

    Marked Mark(std::string_view a_hold)
    {
        Marked     out;
        std::string why;
        const auto where = placement::Aim(why, 800.0f);
        if (!where) {
            out.why = why;
            return out;
        }
        auto*       player = RE::PlayerCharacter::GetSingleton();
        spots::Spot spot;
        spot.hold = a_hold.empty() ? bounties::PlayerHold() : std::string(a_hold);
        if (spot.hold.empty() || !bounties::Info(spot.hold)) {
            out.why = "hold";
            return out;
        }
        auto* cell = player->GetParentCell();
        if (cell && cell->IsInteriorCell()) spot.cell = util::FormKey(cell);
        else spot.world = util::FormKey(player->GetWorldspace());
        spot.kind = "marked";
        spot.x = where->position.x, spot.y = where->position.y, spot.z = where->position.z;
        spot.heading = where->heading * 57.29578f;
        spot.approx = false;
        const auto path = Folder() / "PosterSpots-marked.json";
        const auto text = spots::AppendMarked(ReadText(path), spot);
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
        g_spots.push_back(spot);
        logger::info("Posters: marked {} at ({:.0f}, {:.0f}, {:.0f}) facing {:.0f} in {}", spot.hold, spot.x, spot.y, spot.z, spot.heading,
            spot.cell.empty() ? spot.world : spot.cell);
        Update("marked");
        out = { true, {}, spot.hold, path.string(), spot.x, spot.y, spot.z, spot.heading };
        return out;
    }

    std::vector<SpotLine> Report()
    {
        std::vector<SpotLine> out;
        for (const auto& spot : g_spots) {
            const auto* st = g_states.Find(spot.Number());
            const auto* hold = bounties::Table().Find(spot.hold);
            out.push_back({ spot.hold, spot.kind, std::string(bounty::Name(hold ? hold->tier : bounty::Tier::None)), st && st->shown == spots::Show::Poster,
                st && st->shown == spots::Show::Torn, st && st->unusable });
        }
        return out;
    }

    std::optional<wall::Placement> WallBesideDoor(const spots::Spot& a_spot, RE::TESObjectCELL* a_cell, float a_firstSide, std::initializer_list<float> a_along)
    {
        const float        h = a_spot.heading * 0.0174533f;
        const RE::NiPoint3 door{ a_spot.x, a_spot.y, a_spot.z };
        const RE::NiPoint3 forward{ std::sin(h), std::cos(h), 0 }, right{ std::cos(h), -std::sin(h), 0 };
        wall::Rules        rules;
        rules.minAbove = 110.0f;
        rules.maxAbove = 190.0f;
        for (const float side : { a_firstSide, -a_firstSide }) {
            for (const float along : a_along) {
                const auto at = door + right * (side * along) + RE::NiPoint3{ 0, 0, 150 };
                for (const float dir : { 1.0f, -1.0f }) {
                    const auto hit = placement::Ray(a_cell, at + forward * (dir * 120.0f), at - forward * (dir * 120.0f));
                    if (!hit) continue;
                    const RE::NiPoint3 point{ hit->point.x, hit->point.y, hit->point.z };
                    if (point.GetDistance(at) > 110.0f) continue;
                    if (auto where = wall::OnWall(*hit, door.z, rules)) return where;
                }
            }
        }
        return std::nullopt;
    }

    const std::vector<spots::Spot>& Spots() { return g_spots; }
    RE::TESObjectREFR*              AnchorOf(const spots::Spot& a_spot) { return Anchor(a_spot); }
    RE::TESObjectCELL*              LoadedCellOf(const spots::Spot& a_spot) { return LoadedCell(a_spot); }

    std::string DressForTest(RE::TESObjectREFR* a_ref, std::string_view a_hold)
    {
        if (!a_ref || !a_ref->Get3D()) return "not loaded";
        const auto path = posters::Texture(a_hold);
        if (!path) return "no texture drawn";
        return std::string(dress::Dress(a_ref->Get3D(), kFace, *path));
    }

    void Register()
    {
        saves::Register({ kStates, spots::Table::kVersion, [] { return g_states.Write(); },
            [](const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version) { return g_states.Read(a_bytes, a_version); },
            [] {
                g_states.Clear();
                g_ready = false;
            }, false });  // includes empty spots visited by the poll
        saves::Register({ kKeepsakes, spots::Keepsakes::kVersion, [] { return g_keepsakes.Write(); },
            [](const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version) { return g_keepsakes.Read(a_bytes, a_version); },
            [] { g_keepsakes.Clear(); } });
        saves::OnLoaded([] {
            // a placed poster the co-save no longer lists as shown (an older save) is matched again by its owner
            for (auto& state : g_states.All())
                if (state.placed && !saves::Placed().Find(state.placed)) state.placed = 0, state.shown = spots::Show::Nothing;
            g_ready = true;
        });
    }

    void Install()
    {
        LoadSpots();
        static Sinks sinks;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESCellFullyLoadedEvent>(&sinks);
            events->AddEventSink<RE::TESObjectLoadedEvent>(&sinks);
        }
        bounties::OnChange(OnBounty);
        textures::OnReady([](const std::string& a_slot, const std::string&) {
            if (!a_slot.starts_with("poster:")) return;
            const auto hold = a_slot.substr(7);
            for (const auto& spot : g_spots)
                if (spot.hold == hold)
                    if (const auto* st = g_states.Find(spot.Number())) DressRef(RefOf(*st), hold);
        });
        hub::OnSettingsChanged([](const Settings& a_before, const Settings& a_after) {
            if (a_before.posters != a_after.posters) Update(a_after.posters ? "posters switched on" : "posters switched off");
        });
        placement::OnActivate(forms::kPoster, TearDown);
        placement::OnActivate(forms::kPosterTorn, TearDown);
        reading::OnOpen(forms::kPosterKeepsakeFirst, forms::kPosterKeepsakeCount, [](std::uint32_t a_book) { hub::Open("posters", std::format("keepsake:{}", a_book)); });
        hub::SetItems("posters", Items);
        // DKS-61: the Wanted posters page's "Mark a poster wall here" (its button comes after the player's look at the
        // mockup), the same as /keepsakes.poster.mark: the wall the player looked at, in the hold they stand in
        hub::OnRequest("posterMark", [](const json::Value&) -> std::optional<std::string> {
            auto reply = json::Value::Obj();
            if (!gamethread::On()) {
                reply.Set("ok", json::Value::Boolean(false));
                reply.Set("why", json::Value::Str("busy"));
                return reply.Dump();
            }
            const auto m = Mark("");
            const auto lang = util::Language();
            reply.Set("ok", json::Value::Boolean(m.ok));
            reply.Set("why", json::Value::Str(m.ok ? std::string() : m.why));
            reply.Set("hold", json::Value::Str(m.ok ? HoldName(m.hold) : std::string()));
            // the page says it in the player's words: done, or why not (the aim's reason as placing says it)
            if (m.ok) reply.Set("said", json::Value::Str(Format("Posters will go up on this wall in {0}.", lang, { HoldName(m.hold) })));
            else if (m.why == "hold") reply.Set("error", json::Value::Str(std::string(Translate("Stand in a hold's town to mark its wall.", lang))));
            else {
                const auto key = wall::HintKey(m.why);
                reply.Set("error", json::Value::Str(std::string(Translate(key.empty() ? "That isn't a wall that can take it. Look at a wall." : key, lang))));
            }
            return reply.Dump();
        });
        // DKS-57: a kept poster hung at home, moved, or taken down
        hub::OnRequest("posterHang", [](const json::Value& a_payload) -> std::optional<std::string> {
            const auto book = static_cast<std::uint32_t>(a_payload["book"].IsNumber() ? a_payload["book"].AsNumber() : -1);
            if (gamethread::On()) return BeginHangKept(book);
            gamethread::Run("kept poster hang", [book] { BeginHangKept(book); });
            return std::string(R"({"queued":true})");
        });
        hub::OnRequest("posterTakeDown", [](const json::Value& a_payload) -> std::optional<std::string> {
            const auto book = static_cast<std::uint32_t>(a_payload["book"].IsNumber() ? a_payload["book"].AsNumber() : -1);
            gamethread::Run("kept poster take down", [book] {
                if (auto* kept = g_keepsakes.ForBook(book); kept && kept->placed) TakeDownKept(*kept, "taken down by the player");
                hub::Refresh();
            });
            return std::nullopt;
        });
        hub::OnRequest("libraryOpen", [](const json::Value& a_payload) -> std::optional<std::string> {
            const auto key = a_payload["key"].IsString() ? a_payload["key"].AsString() : "";
            // the Library's Keepsakes shelf holds posters and letters: each opens on its own page
            if (key.starts_with("poster:")) hub::Open("posters", "keepsake:" + key.substr(7));
            else if (key.starts_with("letter:")) hub::Open("letters", key);
            return std::nullopt;
        });
        DovahHub::Timer::Shared().Every(std::chrono::seconds(5), Timer, DovahHub::Timer::LogName("Keepsakes: the poster walls"));
    }
}
