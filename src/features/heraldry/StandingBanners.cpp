#include "pch.h"
#include "Plugin.h"

#include "StandingBanners.h"

#include <chrono>
#include <map>
#include <set>

#include "Cloth.h"
#include "GameThread.h"
#include "Ground.h"
#include "Herald.h"
#include "HomeBanners.h"
#include "Textures.h"
#include "core/Localization.h"

namespace dovah::StandingBanners
{
    namespace
    {
        constexpr std::string_view kPlugin = "DovahHeraldry.esp";
        constexpr RE::FormID       kStanding = 0x801;   // DovahHeraldry_StandingBanner (ACTI)
        constexpr RE::FormID       kPacked = 0x802;     // DovahHeraldry_BannerPacked (MISC)
        constexpr std::string_view kCloth = "BannerCloth";  // the shape tools/blender/banner_model.py names
        constexpr auto             kAfterDrop = std::chrono::seconds(5);
        constexpr auto             kAfterDrag = std::chrono::milliseconds(900);
        constexpr auto             kSettleAtMost = std::chrono::seconds(30);
        constexpr float            kPlacementReach = 400.0f;

        struct Forms
        {
            RE::TESObjectACTI* standing = nullptr;
            RE::TESObjectMISC* packed = nullptr;
        };

        const Forms& Get()
        {
            static Forms forms;
            static bool  looked = false;
            if (!looked) {
                looked = true;
                if (auto* data = RE::TESDataHandler::GetSingleton()) {
                    forms.standing = data->LookupForm<RE::TESObjectACTI>(kStanding, kPlugin);
                    forms.packed = data->LookupForm<RE::TESObjectMISC>(kPacked, kPlugin);
                }
                if (forms.standing && forms.packed) logger::info("standing banners: {} has the standing banner and its packed form", kPlugin);
                else logger::warn("standing banners: {} (or its standing banner) is not loaded; banners can't be set up", kPlugin);
            }
            return forms;
        }

        // ---- DHR-49: "Take down" in the chosen language ---------------------------------------------------------------
        // The esp's activate text override is English. The game asks the activator for its prompt ("Take down" and the
        // item's name) every frame the crosshair is on it; for ours, the English word is swapped for the chosen
        // language's. Every other activator is left as the game wrote it.
        constexpr std::string_view kEnglish = "Take down";
        std::string                g_takeDown;  // game thread
        std::string                g_language = "en";

        struct ActivateText
        {
            static bool thunk(RE::TESObjectACTI* a_this, RE::TESObjectREFR* a_activator, RE::BSString& a_dst)
            {
                const bool shown = func(a_this, a_activator, a_dst);
                if (!shown || !a_this || g_takeDown.empty() || g_takeDown == kEnglish ||
                    (a_this != Get().standing && a_this != HomeBanners::StandBase() && a_this != HomeBanners::WallBase()))
                    return shown;
                const std::string_view now(a_dst.c_str() ? a_dst.c_str() : "");
                if (now.starts_with(kEnglish)) {
                    const auto text = g_takeDown + std::string(now.substr(kEnglish.size()));
                    a_dst = text.c_str();
                }
                return shown;
            }
            static inline REL::Relocation<decltype(thunk)> func;
        };

        // the standing banners whose 3D is loaded, to dress again when a new texture is ready
        std::vector<RE::ObjectRefHandle> g_loaded;
        // DHR-41: banners given to followers: the banner's form id and the follower's key
        std::map<RE::FormID, std::string> g_owners;

        std::string OwnerOf(const RE::TESObjectREFR* a_ref)
        {
            const auto it = a_ref ? g_owners.find(a_ref->GetFormID()) : g_owners.end();
            return it == g_owners.end() ? std::string("player") : it->second;
        }

        void Remove(RE::TESObjectREFR* a_ref)
        {
            if (!a_ref) return;
            a_ref->Disable();
            a_ref->SetDelete(true);
        }

        // DHR-79: a banner just set up has no 3D until the game loads it, a few frames later, and the 3D-loaded event can't
        // be counted on for a reference made in play (DHR-61, and the home banners' stand in the 21 Nov run). So it is
        // looked at once a frame, one hand-off a frame on the pump, until its 3D is there; then it is dressed and kept
        // with the loaded ones, to dress again when a new texture is ready.
        constexpr int        kLoadFrames = 900;  // about fifteen seconds
        std::set<RE::FormID> g_loading;          // banners waiting for their 3D; game thread

        void DressAndLog(RE::TESObjectREFR* a_ref);

        void DressWhenLoaded(RE::ObjectRefHandle a_banner, RE::FormID a_id, int a_left)
        {
            GameThread::Defer("dressing a standing banner", [a_banner, a_id, a_left] {
                auto banner = a_banner.get();
                if (!banner || banner->IsDisabled() || banner->IsDeleted()) {
                    g_loading.erase(a_id);
                    return;
                }
                if (!banner->Get3D()) {
                    if (a_left > 0) {
                        DressWhenLoaded(a_banner, a_id, a_left - 1);
                    } else {
                        g_loading.erase(a_id);
                        logger::warn("standing banners: {:08X}: its 3D still isn't loaded; it's dressed when it is", a_id);
                    }
                    return;
                }
                g_loading.erase(a_id);
                if (std::ranges::find(g_loaded, a_banner) == g_loaded.end()) g_loaded.push_back(a_banner);
                DressAndLog(banner.get());
            });
        }

        void DressAndLog(RE::TESObjectREFR* a_ref)
        {
            GameThread::Note("dressing a standing banner");
            if (!a_ref) return;
            if (!a_ref->Get3D()) {
                if (g_loading.insert(a_ref->GetFormID()).second) DressWhenLoaded(a_ref->CreateRefHandle(), a_ref->GetFormID(), kLoadFrames);
                return;
            }
            // DHR-82: its cloth moves, whatever it shows
            if (const auto sway = Cloth::Sway(a_ref); sway != "already") logger::info("standing banners: {:08X}: {}", a_ref->GetFormID(), sway);
            const auto owner = OwnerOf(a_ref);
            const auto path = Textures::Current(owner, Textures::Kind::Cloth);
            if (!path) {
                if (owner != "player") Herald::UseTextures(owner);  // drawn, then dressed when ready
                logger::info("standing banners: {:08X}: plain linen for now (no texture yet: no arms yet, or still being drawn)", a_ref->GetFormID());
                return;
            }
            const auto result = Cloth::Dress(a_ref->Get3D(), kCloth, *path);
            if (result != "already")
                logger::info("standing banners: {:08X}: {} ({})", a_ref->GetFormID(), result == "dressed" ? (owner == "player" ? "shows your design" : "shows " + owner + "'s arms") : "not dressed yet",
                             result == "dressed" ? *path : std::string(result));
        }

        // DHR-41: a packed banner given to a follower: they set it up beside them, facing the player, as theirs
        // DHR-114: each standing banner in a cell, found, logged and dressed (or watched until its 3D is there). Its 3D-loaded
        // event never comes for a banner set up in play, so this is how a banner from an earlier session, or one in a cell
        // just walked into, is dressed at all. Game thread.
        int DressIn(RE::TESObjectCELL* a_cell, std::string_view a_why)
        {
            if (!a_cell || !Get().standing) return 0;
            int found = 0;
            a_cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
                if (!a_ref || a_ref->GetBaseObject() != Get().standing || a_ref->IsDisabled() || a_ref->IsDeleted())
                    return RE::BSContainer::ForEachResult::kContinue;
                ++found;
                const auto at = a_ref->GetPosition();
                const auto owner = OwnerOf(a_ref);
                logger::info("standing banners: {:08X}: found at ({:.0f}, {:.0f}, {:.0f}) in {:08X}, {} ({}; its 3D {})", a_ref->GetFormID(), at.x, at.y, at.z,
                             a_cell->GetFormID(), owner == "player" ? std::string("yours") : owner + "'s", a_why, a_ref->Get3D() ? "loaded" : "not loaded yet");
                const auto handle = a_ref->CreateRefHandle();
                if (a_ref->Get3D() && std::ranges::find(g_loaded, handle) == g_loaded.end()) g_loaded.push_back(handle);
                DressAndLog(a_ref);
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return found;
        }

        // DHR-114: the cells loaded around the player, walked as DHR-52 walks them for a shield on the ground (the interior,
        // or the attached cells of the grid; never RE::TES::ForEachReference, which reaches the sky cell)
        void DressLoaded(std::string_view a_why)
        {
            auto* tes = RE::TES::GetSingleton();
            if (!tes || !Get().standing) return;
            int cells = 0, found = 0;
            if (auto* inside = tes->interiorCell) {
                ++cells;
                found += DressIn(inside, a_why);
            } else if (auto* grid = tes->gridCells) {
                for (std::uint32_t x = 0; x < grid->length; ++x)
                    for (std::uint32_t y = 0; y < grid->length; ++y)
                        if (auto* cell = grid->GetCell(x, y); cell && cell->IsAttached()) {
                            ++cells;
                            found += DressIn(cell, a_why);
                        }
            }
            logger::info("standing banners: {} in the {} loaded cell{} ({})", found, cells, cells == 1 ? "" : "s", a_why);
        }

        // DHR-119: how many of an item a reference holds
        std::int32_t Holds(RE::TESObjectREFR* a_ref, RE::TESBoundObject* a_item)
        {
            if (!a_ref || !a_item) return 0;
            const auto counts = a_ref->GetInventoryCounts([a_item](RE::TESBoundObject& a_object) { return &a_object == a_item; });
            const auto it = counts.find(a_item);
            return it == counts.end() ? 0 : it->second;
        }

        void GiveTo(RE::ActorHandle a_follower)
        {
            GameThread::Note("a follower setting up a standing banner");
            auto  follower = a_follower.get();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!follower || !player || !follower->GetParentCell() || !Get().standing || !Get().packed) return;
            const auto key = Herald::KeyOf(follower.get());
            if (key.empty() || key == "player") return;
            // DHR-119: the bundle may have left them before this frame (taken back, or moved on): then nothing is set up,
            // and nothing is given back that was never taken
            if (Holds(follower.get(), Get().packed) <= 0) {
                logger::info("standing banners: {} no longer holds the packed banner; nothing set up", key);
                return;
            }
            // beside the follower, its front to the player. DHR-93: on whichever side has room (no wall or table in the
            // way), standing on the ground there, not at the follower's height over a step or a slope
            const float        heading = follower->GetAngleZ();
            const RE::NiPoint3 side{ std::cos(heading), -std::sin(heading), 0.0f };
            const RE::NiPoint3 chest{ 0.0f, 0.0f, 64.0f };
            auto*              cell = follower->GetParentCell();
            const auto         feet = follower->GetPosition();
            auto               position = feet + side * 70.0f;
            position.z = feet.z;
            for (const float way : { 1.0f, -1.0f }) {
                auto at = feet + side * (70.0f * way);
                if (Ground::FirstHit(cell, feet + chest, at + side * (30.0f * way) + chest, follower.get())) continue;
                const auto floor = Ground::Below(cell, at, 48.0f, 96.0f, follower.get());
                if (!floor) continue;
                at.z = *floor;
                position = at;
                break;
            }
            follower->RemoveItem(Get().packed, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            auto ref = follower->PlaceObjectAtMe(Get().standing, true);
            if (!ref) {
                logger::error("standing banners: {} could not set up the banner; it went back to your inventory", key);
                player->AddObjectToContainer(Get().packed, nullptr, 1, nullptr);
                return;
            }
            const auto toPlayer = player->GetPosition() - position;
            ref->data.angle = RE::NiPoint3{ 0.0f, 0.0f, std::atan2(toPlayer.x, toPlayer.y) };
            ref->SetPosition(position);
            g_owners[ref->GetFormID()] = key;
            Herald::UseTextures(key);
            logger::info("standing banners: {} set up {:08X} at ({:.0f}, {:.0f}, {:.0f}); it shows their arms", key, ref->GetFormID(), position.x, position.y, position.z);
            DressAndLog(ref.get());
        }

        bool InParty(RE::Actor* a_actor)
        {
            if (!a_actor || a_actor->IsPlayerRef() || a_actor->IsDead()) return false;
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* followers = data ? data->LookupForm<RE::TESFaction>(0x5C84E, "Skyrim.esm") : nullptr;
            return a_actor->IsPlayerTeammate() || (followers && a_actor->IsInFaction(followers) && a_actor->GetFactionRank(followers, false) >= 0);
        }

        // As with DovahWorks' machines, a drop or release starts a placement prompt. A new placement, a grab,
        // or a save change invalidates any pending prompt or answer. Game thread only.
        RE::ObjectRefHandle g_pendingPlacement;
        std::uint64_t       g_placementTicket = 0;

        void CancelPlacement()
        {
            g_pendingPlacement.reset();
            ++g_placementTicket;
        }

        bool Loose(RE::TESObjectREFR* a_ref)
        {
            return a_ref && a_ref->IsDynamicForm() && Get().packed && a_ref->GetBaseObject() == Get().packed &&
                   !a_ref->IsDisabled() && !a_ref->IsDeleted() && a_ref->GetParentCell();
        }

        bool InPlacementRange(RE::TESObjectREFR* a_packed, RE::PlayerCharacter* a_player, const RE::NiPoint3& a_position)
        {
            auto* cell = a_player->GetParentCell();
            if (!cell || a_player->GetPosition().GetSquaredDistance(a_position) > kPlacementReach * kPlacementReach) return false;
            if (cell == a_packed->GetParentCell()) return true;
            return a_player->GetWorldspace() && a_player->GetWorldspace() == a_packed->GetWorldspace();
        }

        // the ground straight down from a_at: the first thing the ray meets that isn't the packed banner itself or
        // someone standing there (as DovahWorks probes the ground under its machines); nullopt if nothing is in reach.
        // DHR-96: the shared probe (Ground.h), 16 units above to 64 below.
        std::optional<float> GroundBelow(RE::TESObjectREFR* a_packed, const RE::NiPoint3& a_at)
        {
            return Ground::Below(a_packed->GetParentCell(), a_at, 16.0f, 64.0f, a_packed);
        }

        void SetUpWhereItLies(RE::TESObjectREFR* a_packed, RE::PlayerCharacter* a_player, RE::NiPoint3 a_position)
        {
            GameThread::Note("setting up a standing banner");
            const auto ground = GroundBelow(a_packed, a_position);
            if (!ground) {
                logger::warn("standing banners: no ground found below packed banner {:08X}", a_packed->GetFormID());
                port::DebugNotification(Translate("No ground found. Move the packed banner and try again.", g_language).data());
                return;
            }
            a_position.z = *ground;
            const auto count = (std::max<std::int32_t>)(a_packed->extraList.GetCount(), 1);
            const auto toPlayer = a_player->GetPosition() - a_position;
            const RE::NiPoint3 angle{ 0.0f, 0.0f, std::atan2(toPlayer.x, toPlayer.y) };
            // made where it stands, upright, before the game loads its collision (as DovahWorks places its machines)
            auto* data = RE::TESDataHandler::GetSingleton();
            auto  ref = data && Get().standing ? data->CreateReferenceAtLocation(Get().standing, a_position, angle, a_packed->GetParentCell(), a_packed->GetWorldspace(), nullptr, nullptr,
                                   RE::ObjectRefHandle(), true, true).get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!ref) {
                logger::error("standing banners: could not set one up; the packed banner stays where it is");
                return;
            }
            Remove(a_packed);
            if (count > 1) a_player->AddObjectToContainer(Get().packed, nullptr, count - 1, nullptr);  // one banner per drop
            const auto* cell = ref->GetParentCell();
            logger::info("standing banners: set up {:08X} at ({:.0f}, {:.0f}, {:.0f}) in {} (persistent {})", ref->GetFormID(), a_position.x, a_position.y, a_position.z,
                cell && cell->GetFormEditorID() && *cell->GetFormEditorID() ? cell->GetFormEditorID() : "an exterior cell", ref->IsPersistent());
            DressAndLog(ref.get());
        }

        void QueuePlacement(RE::ObjectRefHandle a_packed, std::chrono::milliseconds a_delay);

        class PlacementAnswer final : public RE::IMessageBoxCallback
        {
        public:
            PlacementAnswer(std::uint64_t a_ticket, RE::NiPoint3 a_position) : ticket_(a_ticket), position_(a_position) {}

            void Run(std::uint8_t a_answer) override  // DHUB-215: 8b032fa passes the button index as a byte
            {
                GameThread::Defer("setting up a standing banner", [ticket = ticket_, position = position_, a_answer] {
                    if (ticket != g_placementTicket) return;
                    const auto packed = g_pendingPlacement.get();
                    CancelPlacement();
                    // The native message box reports the button's zero-based index.
                    if (a_answer != 0 || !Loose(packed.get())) return;
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    const auto* model = packed->Get3D();
                    if (!player || !model || player->GetGrabbedRef() || !InPlacementRange(packed.get(), player, model->world.translate)) return;
                    // DHR-86: moved since the prompt (nudged as it opened): asked again where it lies now, never nothing
                    if (position.GetSquaredDistance(model->world.translate) > 4.0f) {
                        logger::info("standing banners: {:08X} moved since the prompt; asking again where it lies now", packed->GetFormID());
                        QueuePlacement(packed->CreateRefHandle(), kAfterDrag);
                        return;
                    }
                    SetUpWhereItLies(packed.get(), player, position);
                });
            }

        private:
            std::uint64_t ticket_;
            RE::NiPoint3  position_;
        };

        void AskToPlace(std::uint64_t a_ticket, const RE::NiPoint3& a_position)
        {
            auto* factories = RE::MessageDataFactoryManager::GetSingleton();
            auto* strings = RE::InterfaceStrings::GetSingleton();
            const auto* creator = factories && strings ? factories->GetCreator<RE::MessageBoxData>(strings->messageBoxData) : nullptr;
            auto* box = creator ? creator->Create() : nullptr;
            if (!box) {
                CancelPlacement();
                logger::warn("standing banners: could not open the placement prompt");
                return;
            }
            box->bodyText = Translate("Set up the standing banner here?", g_language).data();
            box->buttonText.push_back(Translate("Place here", g_language).data());
            box->buttonText.push_back(Translate("Keep moving", g_language).data());
            box->callback = RE::make_smart<PlacementAnswer>(a_ticket, a_position);
            // DHUB-215: 8b032fa's names for the same fields (0x38, 0x48), and its home for the same queue call (51422, 52271)
            box->warningType = 10;
            box->menuDepth = 4;
            RE::MessageBoxMenu::QueueMessage(box);
        }

        using Clock = std::chrono::steady_clock;

        bool InMenu(RE::UI* a_ui)
        {
            return a_ui->GameIsPaused() || a_ui->IsMenuOpen(RE::InventoryMenu::MENU_NAME) || a_ui->IsMenuOpen(RE::ContainerMenu::MENU_NAME) ||
                   a_ui->IsMenuOpen(RE::BarterMenu::MENU_NAME) || a_ui->IsMenuOpen(RE::Console::MENU_NAME) || a_ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) ||
                   a_ui->IsMenuOpen(RE::MessageBoxMenu::MENU_NAME);
        }

        // a_last: when it last looked. DHR-86: time paused or in a menu doesn't count, so the delay and the deadline move
        // on by it (a banner dropped from the inventory, the inventory left open a minute, still asks once it settles)
        void WaitForPlacement(std::uint64_t a_ticket, Clock::time_point a_due, Clock::time_point a_deadline, Clock::time_point a_last)
        {
            GameThread::Defer("confirming a standing banner's placement", [a_ticket, a_due, a_deadline, a_last] {
                if (a_ticket != g_placementTicket) return;
                const auto packed = g_pendingPlacement.get();
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* ui = RE::UI::GetSingleton();
                const auto now = Clock::now();
                if (!Loose(packed.get()) || !player || !ui) {
                    CancelPlacement();
                    return;
                }
                if (InMenu(ui)) {
                    const auto away = now - a_last;
                    WaitForPlacement(a_ticket, a_due + away, a_deadline + away, now);
                    return;
                }
                if (now >= a_deadline) {
                    CancelPlacement();
                    return;
                }
                if (now < a_due) {
                    WaitForPlacement(a_ticket, a_due, a_deadline, now);
                    return;
                }

                // Havok moves the 3D when the bundle rolls or is dragged. The reference position can still be at the drop.
                const auto* model = packed->Get3D();
                const auto position = model ? model->world.translate : packed->GetPosition();
                if (!InPlacementRange(packed.get(), player, position)) {
                    CancelPlacement();
                    return;
                }

                RE::NiPoint3 velocity{};
                if (model) packed->GetLinearVelocity(velocity);
                if (!model || velocity.SqrLength() > 4.0f || player->GetGrabbedRef()) {
                    WaitForPlacement(a_ticket, a_due, a_deadline, now);
                    return;
                }
                AskToPlace(a_ticket, position);
            });
        }

        void QueuePlacement(RE::ObjectRefHandle a_packed, std::chrono::milliseconds a_delay)
        {
            g_pendingPlacement = a_packed;
            const auto now = Clock::now();
            const auto due = now + a_delay;
            WaitForPlacement(++g_placementTicket, due, due + kSettleAtMost, now);
        }

        // DHR-79: the drop event may carry the FF-prefixed form ID in the handle field. The reference may take
        // a few frames to resolve. Grab/release also works for loose banners already in a save.
        constexpr int kFindFrames = 180;

        void FindDropped(RE::ObjectRefHandle a_handle, std::uint64_t a_ticket, int a_left)
        {
            if (a_ticket != g_placementTicket) return;
            const auto raw = a_handle.native_handle();
            auto ref = raw >= 0xFF000000u ? RE::NiPointer<RE::TESObjectREFR>(RE::TESForm::LookupByID<RE::TESObjectREFR>(raw)) : a_handle.get();
            if (Loose(ref.get())) {
                QueuePlacement(ref->CreateRefHandle(), kAfterDrop);
            } else if (raw && a_left > 0) {
                GameThread::Defer("a dropped packed banner", [a_handle, a_ticket, a_left] { FindDropped(a_handle, a_ticket, a_left - 1); });
            } else {
                logger::warn("standing banners: could not resolve packed banner {:08X} from the drop; grab and release it to place it", raw);
            }
        }

        void TakeDown(RE::ObjectRefHandle a_banner)
        {
            GameThread::Note("taking down a standing banner");
            auto  banner = a_banner.get();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!banner || !player || banner->IsDisabled() || banner->IsDeleted() || !Get().packed) return;
            // DHR-104, DHR-107: a home's own stand or wall banner: the home is kept as having had it taken down
            const auto* takenBase = banner->GetBaseObject();
            if ((takenBase == HomeBanners::StandBase() || takenBase == HomeBanners::WallBase()) && !HomeBanners::MarkStandPacked(banner->GetParentCell())) return;
            const auto id = banner->GetFormID();
            g_owners.erase(id);
            Remove(banner.get());
            player->AddObjectToContainer(Get().packed, nullptr, 1, nullptr);
            logger::info("standing banners: took down {:08X}; the packed banner is back in your inventory", id);
        }

        struct Sink final : RE::BSTEventSink<RE::TESContainerChangedEvent>, RE::BSTEventSink<RE::TESActivateEvent>, RE::BSTEventSink<RE::TESObjectLoadedEvent>,
                            RE::BSTEventSink<RE::TESGrabReleaseEvent>, RE::BSTEventSink<RE::TESCellFullyLoadedEvent>
        {
            // DHR-114: a cell walked into (an exterior cell coming into the grid, or an interior): its standing banners are
            // found and dressed on the game thread, a frame later, if the cell is still loaded then
            RE::BSEventNotifyControl ProcessEvent(const RE::TESCellFullyLoadedEvent* a_event, RE::BSTEventSource<RE::TESCellFullyLoadedEvent>*) override
            {
                if (!a_event || !a_event->cell || !Get().standing) return RE::BSEventNotifyControl::kContinue;
                GameThread::Defer("standing banners in a loaded cell", [id = a_event->cell->GetFormID()] {
                    auto* cell = RE::TESForm::LookupByID<RE::TESObjectCELL>(id);
                    if (cell && cell->IsAttached()) DressIn(cell, "its cell loaded");
                });
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* a_event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
            {
                if (!a_event || !Get().packed || a_event->baseObj != Get().packed->GetFormID()) return RE::BSEventNotifyControl::kContinue;
                if (a_event->oldContainer != 0x14 && a_event->newContainer != 0x14) return RE::BSEventNotifyControl::kContinue;
                // DHR-79: every move of the packed banner in or out of the player's pack, with what the event carried
                logger::info("standing banners: packed banner moved from {:08X} to {:08X}, count {}, reference handle {:08X}", a_event->oldContainer,
                             a_event->newContainer, a_event->itemCount, a_event->reference.native_handle());
                if (a_event->oldContainer != 0x14) return RE::BSEventNotifyControl::kContinue;
                if (a_event->newContainer == 0) {
                    GameThread::DeferInThisSave("a dropped packed banner", [handle = a_event->reference] {  // DHR-118
                        port::DebugNotification(Translate("Grab the packed banner to move it. Release it when it is in position.", g_language).data());
                        CancelPlacement();
                        FindDropped(handle, g_placementTicket, kFindFrames);
                    });
                    return RE::BSEventNotifyControl::kContinue;
                }
                // DHR-41: given to a follower: they set it up as theirs
                auto* to = RE::TESForm::LookupByID<RE::Actor>(a_event->newContainer);
                if (InParty(to))
                    GameThread::DeferInThisSave("a follower setting up a standing banner", [handle = to->CreateRefHandle()] { GiveTo(handle); });  // DHR-118
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_event, RE::BSTEventSource<RE::TESActivateEvent>*) override
            {
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!a_event || !player || !a_event->objectActivated || a_event->actionRef.get() != player) return RE::BSEventNotifyControl::kContinue;
                const auto* base = a_event->objectActivated->GetBaseObject();
                if (!base || (base != Get().standing && base != HomeBanners::StandBase() && base != HomeBanners::WallBase())) return RE::BSEventNotifyControl::kContinue;
                GameThread::DeferInThisSave("taking down a standing banner", [handle = a_event->objectActivated->CreateRefHandle()] { TakeDown(handle); });  // DHR-118
                return RE::BSEventNotifyControl::kContinue;
            }

            // its 3D comes in after it is set up and on every visit: dress it a moment later, once the 3D is attached.
            // DHR-83: this event can come on a loading thread (the 21 Nov run), so only the look at what loaded is done
            // here; the loaded list is the game thread's, changed there with the dressing.
            RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent* a_event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
            {
                if (!a_event || !Get().standing) return RE::BSEventNotifyControl::kContinue;
                auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_event->formID);
                if (!ref || ref->GetBaseObject() != Get().standing) return RE::BSEventNotifyControl::kContinue;
                GameThread::Defer("dressing a standing banner", [handle = ref->CreateRefHandle(), loaded = a_event->loaded] {
                    std::erase(g_loaded, handle);
                    auto banner = handle.get();
                    if (!banner) return;
                    logger::info("standing banners: {:08X}: its 3D {}", banner->GetFormID(), loaded ? "loaded" : "unloaded");  // DHR-114
                    if (!loaded) return;
                    g_loaded.push_back(handle);
                    DressAndLog(banner.get());
                });
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESGrabReleaseEvent* a_event, RE::BSTEventSource<RE::TESGrabReleaseEvent>*) override
            {
                if (!a_event || !a_event->ref) return RE::BSEventNotifyControl::kContinue;
                GameThread::Defer("moving a packed banner", [ref = a_event->ref, grabbed = a_event->grabbed] {
                    if (!Loose(ref.get())) return;
                    if (grabbed) CancelPlacement();
                    else QueuePlacement(ref->CreateRefHandle(), kAfterDrag);
                });
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void Install()
    {
        {
            REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_TESObjectACTI[0] };  // DHR-49: the prompt's first word
            ActivateText::func = vtbl.write_vfunc(0x4C, ActivateText::thunk);
        }
        static Sink sink;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
            events->AddEventSink<RE::TESContainerChangedEvent>(&sink);
            events->AddEventSink<RE::TESActivateEvent>(&sink);
            events->AddEventSink<RE::TESObjectLoadedEvent>(&sink);
            events->AddEventSink<RE::TESGrabReleaseEvent>(&sink);
            events->AddEventSink<RE::TESCellFullyLoadedEvent>(&sink);  // DHR-114
        }
        // a new design: dress every standing banner in view that shows it (the player's, or that follower's) now
        Textures::OnReady([](const std::string& a_actor, Textures::Kind a_kind, const std::string&) {
            if (a_kind != Textures::Kind::Cloth) return;
            std::erase_if(g_loaded, [](const RE::ObjectRefHandle& a_handle) { return !a_handle.get(); });
            for (const auto& handle : g_loaded) {
                if (auto banner = handle.get(); banner && !banner->IsDisabled() && OwnerOf(banner.get()) == a_actor) DressAndLog(banner.get());
            }
        });
        Get();
    }

    std::vector<std::uint8_t> WriteOwners()
    {
        std::vector<std::uint8_t> out;
        const auto                u32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (8 * i))); };
        u32(static_cast<std::uint32_t>(g_owners.size()));
        for (const auto& [id, key] : g_owners) {
            u32(id);
            u32(static_cast<std::uint32_t>(key.size()));
            out.insert(out.end(), key.begin(), key.end());
        }
        return out;
    }

    bool ReadOwners(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version, const SKSE::SerializationInterface* a_intfc)
    {
        g_owners.clear();
        if (a_version != kOwnersVersion) return false;
        std::size_t at = 0;
        bool        ok = true;
        const auto  u32 = [&]() -> std::uint32_t {
            if (at + 4 > a_bytes.size()) { ok = false; return 0; }
            std::uint32_t v = 0;
            for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(a_bytes[at + i]) << (8 * i);
            at += 4;
            return v;
        };
        const auto count = u32();
        if (!ok || count > 4096) return false;
        for (std::uint32_t i = 0; i < count && ok; ++i) {
            RE::FormID id = u32();
            const auto length = u32();
            if (!ok || length > 512 || at + length > a_bytes.size()) return false;
            std::string key(a_bytes.begin() + static_cast<std::ptrdiff_t>(at), a_bytes.begin() + static_cast<std::ptrdiff_t>(at + length));
            at += length;
            RE::FormID now = 0;
            if (a_intfc && a_intfc->ResolveFormID(id, now)) g_owners[now] = std::move(key);
        }
        if (!g_owners.empty()) logger::info("co-save: {} standing banners belong to followers", g_owners.size());
        return ok && at == a_bytes.size();
    }

    void ClearOwners() { g_owners.clear(); }

    // DHR-83: a change of save forgets the prompt and the banners loaded or loading in the game before
    void Reset()
    {
        GameThread::Run("resetting standing banners", [] {
            CancelPlacement();
            g_loaded.clear();
            g_loading.clear();
        });
    }

    // DHR-114: after the load's own work (and Reset, run on the revert before it), on the pump, for this save only
    void Refresh()
    {
        GameThread::After("standing banners after a load", std::chrono::milliseconds(500), [] { DressLoaded("the game loaded"); });
    }

    void SetLanguage(std::string_view a_language)
    {
        g_language = a_language;
        g_takeDown = Translate(kEnglish, g_language);
    }
}
