#include "pch.h"
#include "Plugin.h"

#include "Timer.h"  // DHUB-217: DovahHub's one timer thread (src/Timer.h)

#include "Placement.h"
#include "GameThread.h"

#include <chrono>
#include <map>
#include <thread>

#include "Records.h"
#include "Saves.h"
#include "Util.h"
#include "core/CoSave.h"
#include "core/Forms.h"
#include "core/Gates.h"

namespace keepsakes::placement
{
    namespace
    {
        constexpr auto kTimeout = std::chrono::seconds(30);

        struct Running
        {
            Session                               session;
            RE::ObjectRefHandle                   ghost;
            std::optional<wall::Placement>        last;
            std::chrono::steady_clock::time_point started;
            std::vector<RE::ObjectRefHandle>      extras;  // DKS-54: the footprint's ghosts, one for each Session::extras
            std::string                           why;     // DKS-54: why the spot under the crosshair is refused
            wall::HintClock                       hint;
            float                                 nudge = 0;
        };
        std::optional<Running>                                                  g_running;  // game thread
        std::atomic<bool>                                                       g_active{ false };
        // DKS-54: when the pad's d-pad up last nudged the preview (ms of the steady clock). On a pad that button also opens
        // the Favorites menu, which would cancel the placing: a Favorites menu opening just after it is closed instead.
        std::atomic<std::int64_t>                                               g_nudgedUp{ 0 };
        constexpr std::int64_t                                                  kNudgeMenuMs = 500;

        std::int64_t NowMs()
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }
        std::map<std::uint32_t, std::function<void(RE::TESObjectREFR*)>>        g_activators;

        // DKS-39: the co-save record of the preview a save kept, and what the loaded save said (game thread)
        constexpr std::uint32_t kPreviewRecord = 'PRVW';
        std::uint32_t           g_savedPreview = 0;

        // a reference whose base comes from DovahHubKeepsakes.esp: the preview, a mailbox, a plaque, a poster
        bool OurOwn(const RE::TESObjectREFR* a_ref)
        {
            const auto* base = a_ref ? a_ref->GetBaseObject() : nullptr;
            const auto* file = base ? base->GetFile(0) : nullptr;
            return file && file->GetFilename() == forms::kPlugin;
        }

        // one of the forms a placing session shows as its preview (LettersMailboxes, Trophies)
        bool PreviewForm(const RE::TESObjectREFR* a_ref)
        {
            if (!OurOwn(a_ref)) return false;
            const auto local = a_ref->GetBaseObject()->GetFormID() & 0xFFF;
            // the kept poster's (DKS-57), and the frames' and the writing box's (DKS-62 to DKS-64)
            return local == forms::kMailbox || local == forms::kTrophyPlaque || local == forms::kMaskMount || local == forms::kClubMount ||
                   local == forms::kPoster || local == forms::kPictureFrame || local == forms::kCharterFrame || local == forms::kWritingBox;
        }

        RE::NiPoint3 Forward(const RE::NiMatrix3& a_rotate)
        {
            // the camera looks along its node's +Y
            return { a_rotate.entry[0][1], a_rotate.entry[1][1], a_rotate.entry[2][1] };
        }

        void PutAt(RE::TESObjectREFR* a_ref, const wall::Placement& a_where, float a_out, float a_up)
        {
            const RE::NiPoint3 out{ std::sin(a_where.heading), std::cos(a_where.heading), 0.0f };
            // SetPosition moves the ref (and its 3D) with its current angle, so the angle goes first (DovahHeraldry)
            a_ref->data.angle = RE::NiPoint3{ 0.0f, 0.0f, a_where.heading };
            a_ref->SetPosition(RE::NiPoint3{ a_where.position.x, a_where.position.y, a_where.position.z + a_up } + out * a_out);
        }

        void Finish(bool a_confirmed)
        {
            if (!g_running) return;
            auto running = std::move(*g_running);
            g_running.reset();
            g_active = false;
            if (auto ghost = running.ghost.get()) {
                ghost->Disable();
                ghost->SetDelete(true);
            }
            for (const auto& handle : running.extras)
                if (auto extra = handle.get()) {
                    extra->Disable();
                    extra->SetDelete(true);
                }
            if (a_confirmed && running.last) {
                logger::info("Placing: {} confirmed at ({:.0f}, {:.0f}, {:.0f}) facing {:.0f} degrees", running.session.what, running.last->position.x,
                    running.last->position.y, running.last->position.z, running.last->heading * 57.29578f);
                if (running.session.confirm) running.session.confirm(*running.last);
            } else if (running.session.cancel) {
                running.session.cancel();
            }
        }

        // game thread, every tenth of a second while a session runs: the preview follows the aim
        void Tick()
        {
            if (!g_running) return;
            if (std::chrono::steady_clock::now() - g_running->started > kTimeout) {
                Cancel("timed out");
                util::Notify("Placing cancelled.");
                return;
            }
            std::string why;
            auto        where = Aim(why, g_running->session.rules.reach, g_running->session.rules);
            auto        ghost = g_running->ghost.get();
            g_running->why = where ? std::string() : why;
            // DKS-54: the reason, said once it has held a moment
            if constexpr (gates::kPlacingHints) {
                const auto now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
                if (const auto say = wall::Hint(g_running->hint, where ? std::string_view{} : wall::HintKey(why), now); !say.empty()) util::Notify(say);
            }
            if (!where) {
                g_running->last.reset();
                if (ghost && !ghost->IsDisabled()) ghost->Disable();
                for (const auto& handle : g_running->extras)
                    if (auto extra = handle.get(); extra && !extra->IsDisabled()) extra->Disable();
                return;
            }
            if constexpr (gates::kHeightNudge) {
                if (auto* player = RE::PlayerCharacter::GetSingleton(); player && !g_running->session.rules.surface)  // a table piece stands on its top
                    where->position.z = wall::Nudged(where->position.z, g_running->nudge, player->GetPositionZ(), g_running->session.rules);
            }
            g_running->last = where;
            if (!ghost && g_running->session.preview) {
                if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                    auto placed = player->PlaceObjectAtMe(g_running->session.preview, false);  // not persistent: it never outlives the session
                    if (placed) {
                        g_running->ghost = placed->CreateRefHandle();
                        ghost = placed;
                    }
                }
            }
            if (ghost) {
                if (ghost->IsDisabled()) ghost->Enable(false);
                PutAt(ghost.get(), *where, 0, 0);
            }
            // DKS-54: what else will stand there (a pedestal), so it doesn't clip a table or a bed
            if constexpr (gates::kFootprint) {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto& extras = g_running->extras;
                const auto& wanted = g_running->session.extras;
                for (std::size_t i = 0; player && i < wanted.size(); ++i) {
                    if (i >= extras.size()) extras.emplace_back();
                    auto extra = extras[i].get();
                    if (!extra && wanted[i].base)
                        if (auto placed = player->PlaceObjectAtMe(wanted[i].base, false)) {  // never persistent, as the preview
                            extras[i] = placed->CreateRefHandle();
                            extra = placed;
                        }
                    if (!extra) continue;
                    if (extra->IsDisabled()) extra->Enable(false);
                    const RE::NiPoint3 out{ std::sin(where->heading), std::cos(where->heading), 0.0f };
                    const RE::NiPoint3 across{ std::cos(where->heading), -std::sin(where->heading), 0.0f };
                    auto p = RE::NiPoint3{ where->position.x, where->position.y, where->position.z } + across * wanted[i].across + out * wanted[i].out;
                    if (wanted[i].onFloor) {
                        RE::CFilter info{};  // DHUB-217: CommonLibSSE-NG 8b032fa hands the same 32 bits back as a CFilter
                        player->GetCollisionFilterInfo(info);
                        const auto floor = Ray(player->GetParentCell(), p + RE::NiPoint3{ 0, 0, 40 }, p - RE::NiPoint3{ 0, 0, 600 }, info.filter & 0xFFFF0000u);
                        p.z = floor ? floor->point.z : player->GetPositionZ();
                    }
                    PutAt(extra.get(), wall::Placement{ { p.x, p.y, p.z }, where->heading }, 0, wanted[i].up);
                }
            }
        }

        // DHUB-217: one beat of DovahHub's shared timer (src/Timer.h, DHUB-193), in place of a sleeping thread of its own
        void Ticker()
        {
            if (g_active) gamethread::Run("placing", [] { Tick(); });
        }

        // DKS-54: a step up or down for the preview's height: Page Up and Page Down, the mouse wheel, or the pad's d-pad (the
        // pad's buttons are the player's choice; asked with the mockup). 0 for any other button.
        int NudgeOf(const RE::ButtonEvent& a_button, const RE::UserEvents& a_names)
        {
            const auto& user = a_button.QUserEvent();
            if (user == a_names.zoomIn) return 1;
            if (user == a_names.zoomOut) return -1;
            const auto code = a_button.GetIDCode();
            switch (a_button.GetDevice()) {
            case RE::INPUT_DEVICE::kKeyboard: return code == 0xC9 ? 1 : code == 0xD1 ? -1 : 0;  // DIK_PRIOR, DIK_NEXT
            case RE::INPUT_DEVICE::kGamepad: return code == 0x0001 ? 1 : code == 0x0002 ? -1 : 0;  // XINPUT d-pad up, down
            default: return 0;
            }
        }

        struct Sinks final : RE::BSTEventSink<RE::InputEvent*>, RE::BSTEventSink<RE::MenuOpenCloseEvent>, RE::BSTEventSink<RE::TESActivateEvent>
        {
            RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events, RE::BSTEventSource<RE::InputEvent*>*) override
            {
                if (!g_active || !a_events) return RE::BSEventNotifyControl::kContinue;
                const auto* names = RE::UserEvents::GetSingleton();
                if (!names) return RE::BSEventNotifyControl::kContinue;
                for (auto* e = *a_events; e; e = e->next) {
                    const auto* button = e->AsButtonEvent();
                    if (!button || !button->IsDown()) continue;
                    const auto& user = button->QUserEvent();
                    if (user == names->activate) {
                        gamethread::Run("placing input", [] {
                            if (!g_running) return;
                            if (!g_running->last) {
                                // DKS-54: the real reason, once the player has seen the hints
                                const auto key = gates::kPlacingHints ? wall::HintKey(g_running->why) : std::string_view{};
                                util::Notify(key.empty() ? "That isn't a wall that can take it. Look at a wall." : key);
                                return;
                            }
                            Finish(true);
                        });
                    } else if (const int steps = NudgeOf(*button, *names); gates::kHeightNudge && steps) {
                        if (steps > 0 && button->GetDevice() == RE::INPUT_DEVICE::kGamepad) g_nudgedUp = NowMs();
                        gamethread::Run("placing input", [steps] {
                            if (g_running) g_running->nudge = wall::Step(g_running->nudge, steps);
                        });
                    } else if (user == names->sneak) {
                        gamethread::Run("placing input", [] {
                            Cancel("cancelled by the player");
                            util::Notify("Placing cancelled.");
                        });
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (!g_active || !a_event || !a_event->opening) return RE::BSEventNotifyControl::kContinue;
                const std::string_view menu = a_event->menuName.c_str();
                if (menu == RE::HUDMenu::MENU_NAME || menu == RE::CursorMenu::MENU_NAME || menu == "Fader Menu" || menu == "LoadWaitSpinner") return RE::BSEventNotifyControl::kContinue;
                // DKS-54: the d-pad's nudge up opened Favorites: closed again, and the placing goes on
                if (gates::kHeightNudge && menu == RE::FavoritesMenu::MENU_NAME && NowMs() - g_nudgedUp.load() < kNudgeMenuMs) {
                    if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(RE::FavoritesMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                    return RE::BSEventNotifyControl::kContinue;
                }
                gamethread::Run("placing cancel", [why = std::string(menu)] { Cancel("a menu opened: " + why); });
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent* a_event, RE::BSTEventSource<RE::TESActivateEvent>*) override
            {
                if (!a_event || !a_event->objectActivated || !a_event->actionRef || !a_event->actionRef->IsPlayerRef()) return RE::BSEventNotifyControl::kContinue;
                auto*       ref = a_event->objectActivated.get();
                const auto* base = ref->GetBaseObject();
                const auto* file = base ? base->GetFile(0) : nullptr;
                if (!file || file->GetFilename() != forms::kPlugin) return RE::BSEventNotifyControl::kContinue;
                const auto local = base->GetFormID() & 0xFFF;
                if (g_activators.contains(local)) {
                    // DKS-46: the Activate that confirms a placing also reaches what the crosshair is on: our own preview
                    // (the mailbox would post letters), or a mailbox or plaque beside the wall. None of ours answers
                    // while placing.
                    if (g_active) {
                        logger::info("Activated: {} ({:08X}) while placing; not answered", base->GetName(), ref->GetFormID());
                        return RE::BSEventNotifyControl::kContinue;
                    }
                    logger::info("Activated: {} ({:08X})", base->GetName(), ref->GetFormID());
                    gamethread::Run("activated", [local, id = ref->GetFormID()] {
                        auto* again = RE::TESForm::LookupByID<RE::TESObjectREFR>(id);
                        if (const auto it = g_activators.find(local); again && it != g_activators.end()) it->second(again);
                    });
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    std::optional<wall::Placement> Aim(std::string& a_why, float a_reach, const wall::Rules& a_rules)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* camera = RE::PlayerCamera::GetSingleton();
        auto* cell = player ? player->GetParentCell() : nullptr;
        auto* world = cell ? cell->GetbhkWorld() : nullptr;
        if (!player || !camera || !camera->cameraRoot || !world) {
            a_why = "no camera or world yet";
            return std::nullopt;
        }
        const auto& frame = camera->cameraRoot->world;
        const auto  from = frame.translate;
        const auto  to = from + Forward(frame.rotate) * a_reach;
        // in the player's collision group, so the player's own body never stops the ray
        RE::CFilter info{};  // DHUB-217: CommonLibSSE-NG 8b032fa hands the same 32 bits back as a CFilter
        player->GetCollisionFilterInfo(info);
        const auto hit = Ray(cell, from, to, info.filter & 0xFFFF0000u);
        if (!hit) {
            a_why = "nothing within reach";
            return std::nullopt;
        }
        if (a_rules.surface) return wall::OnSurface(*hit, player->GetAngleZ(), &a_why);  // DKS-64: a table piece
        auto where = wall::OnWall(*hit, player->GetPositionZ(), a_rules, &a_why);
        if (!where || a_rules.halfWidth <= 0.0f) return where;
        // DKS-34: the object's back must sit flush, so a ray along the wall's normal at each of its corners has to meet
        // the same flat surface as the centre's (a beam, a door frame or a gap beside it refuses the spot)
        const RE::NiPoint3 out{ std::sin(where->heading), std::cos(where->heading), 0.0f };
        std::array<std::optional<wall::Hit>, 4> corners;
        const auto at = wall::Corners(*where, a_rules);
        for (std::size_t i = 0; i < at.size(); ++i) {
            const RE::NiPoint3 c{ at[i].x, at[i].y, at[i].z };
            corners[i] = Ray(cell, c + out * 24.0f, c - out * 24.0f, info.filter & 0xFFFF0000u);
        }
        if (!wall::Flush(*hit, corners, a_rules, &a_why)) return std::nullopt;
        return where;
    }

    std::optional<wall::Hit> Ray(RE::TESObjectCELL* a_cell, const RE::NiPoint3& a_from, const RE::NiPoint3& a_to, std::uint32_t a_filter)
    {
        auto* world = a_cell ? a_cell->GetbhkWorld() : nullptr;
        if (!world) return std::nullopt;
        const float scale = RE::bhkWorld::GetWorldScale();
        // DKS-36: the ray goes on through our own objects. The preview that follows the aim has a collision box, so the
        // next tick's ray met the preview's front, not the wall, and the mailbox stood out from the wall by its depth;
        // the old mailbox being moved is in the way too.
        auto from = a_from;
        for (int pass = 0; pass < 4; ++pass) {
            RE::bhkPickData pick;
            pick.rayInput.from = RE::hkVector4(from * scale);
            pick.rayInput.to = RE::hkVector4(a_to * scale);
            // line of sight: walls, not actors. DHUB-217: CommonLibSSE-NG 8b032fa wraps the same 32 bits in a CFilter
            pick.rayInput.filterInfo.filter = a_filter | static_cast<std::uint32_t>(RE::COL_LAYER::kLOS);
            world->PickObject(pick);
            if (!pick.rayOutput.HasHit()) return std::nullopt;
            const auto point = from + (a_to - from) * pick.rayOutput.hitFraction;
            if (OurOwn(RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable))) {
                const auto step = a_to - point;
                const float left = step.Length();
                if (left < 1.0f) return std::nullopt;
                from = point + step * (1.0f / left);  // a unit past it, and on
                continue;
            }
            float n[4];
            _mm_storeu_ps(n, pick.rayOutput.normal.quad);
            return wall::Hit{ { point.x, point.y, point.z }, { n[0], n[1], n[2] } };
        }
        return std::nullopt;
    }

    RE::TESObjectREFR* PlaceIn(RE::TESBoundObject* a_base, RE::TESObjectREFR* a_anchor, const wall::Placement& a_where, std::string_view a_what)
    {
        if (!a_base || !a_anchor) {
            logger::error("Placed: {} could not be placed (no form or anchor)", a_what);
            return nullptr;
        }
        // placed at the anchor (a reference already in that cell), so it belongs to the anchor's cell, then moved the
        // short way to its wall
        auto ref = a_anchor->PlaceObjectAtMe(a_base, true);
        if (!ref) {
            logger::error("Placed: {} could not be placed", a_what);
            return nullptr;
        }
        const RE::NiPoint3 position{ a_where.position.x, a_where.position.y, a_where.position.z };
        ref->data.angle = RE::NiPoint3{ 0.0f, 0.0f, a_where.heading };  // the angle first, then the position (DovahHeraldry)
        ref->SetPosition(position);
        logger::info("Placed: {} {:08X} in {} at ({:.0f}, {:.0f}, {:.0f}) facing {:.0f} degrees", a_what, ref->GetFormID(), util::FormKey(ref->GetParentCell()),
            position.x, position.y, position.z, a_where.heading * 57.29578f);
        return ref.get();
    }

    RE::TESObjectREFR* Place(RE::TESBoundObject* a_base, const wall::Placement& a_where, std::string_view a_what, float a_out, float a_up)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !a_base) {
            logger::error("Placed: {} could not be placed (no player or no form)", a_what);
            return nullptr;
        }
        auto ref = player->PlaceObjectAtMe(a_base, true);
        if (!ref) {
            logger::error("Placed: {} could not be placed", a_what);
            return nullptr;
        }
        PutAt(ref.get(), a_where, a_out, a_up);
        const auto pos = ref->GetPosition();
        logger::info("Placed: {} {:08X} in {} at ({:.0f}, {:.0f}, {:.0f}) facing {:.0f} degrees", a_what, ref->GetFormID(),
            util::FormKey(ref->GetParentCell()), pos.x, pos.y, pos.z, a_where.heading * 57.29578f);
        return ref.get();
    }

    void Remove(RE::TESObjectREFR* a_ref, std::string_view a_what)
    {
        if (!a_ref) return;
        logger::info("Removed: {} {:08X} from {}", a_what, a_ref->GetFormID(), util::FormKey(a_ref->GetParentCell()));
        a_ref->Disable();
        a_ref->SetDelete(true);
    }

    bool Begin(Session a_session)
    {
        if (g_running) return false;
        logger::info("Placing: {} began", a_session.what);
        g_running = Running{ std::move(a_session), {}, std::nullopt, std::chrono::steady_clock::now() };
        g_active = true;
        util::Notify("Look at a wall and press Activate to hang it. Sneak to cancel.");
        return true;
    }

    bool Active() { return g_active; }

    void Cancel(std::string_view a_why)
    {
        if (!g_running) return;
        logger::info("Placing: {} cancelled ({})", g_running->session.what, a_why);
        Finish(false);
    }

    void OnActivate(std::uint32_t a_local, std::function<void(RE::TESObjectREFR*)> a_handler) { g_activators[a_local] = std::move(a_handler); }

    void Register()
    {
        // DKS-39: a save written while placing keeps the preview's reference here; after it loads, that preview is
        // nobody's (the session didn't outlive the load) and goes
        saves::Register({ kPreviewRecord, cosave::PreviewRecord::kVersion,
            [] {
                const auto ghost = g_running ? g_running->ghost.get() : RE::NiPointer<RE::TESObjectREFR>();
                return cosave::PreviewRecord::Write(ghost ? ghost->GetFormID() : 0);
            },
            [](const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version) {
                const auto ref = cosave::PreviewRecord::Read(a_bytes, a_version);
                if (!ref) return false;
                g_savedPreview = *ref;
                return true;
            },
            [] { g_savedPreview = 0; }, false });  // a transient preview is not a collection
        // DKS-46: another save loading ends a session of the last one. The menu sink's cancel is a pump job the load
        // can drop, so it is forgotten here too: neither its confirm nor its cancel is the loaded save's, and its preview
        // (never persistent) went with the last save's world.
        saves::OnForget([] {
            if (!g_running) return;
            logger::info("Placing: {} forgotten (another save is loading)", g_running->session.what);
            g_running.reset();
            g_active = false;
        });
        saves::OnLoaded([] {
            const auto id = std::exchange(g_savedPreview, 0u);
            if (!id) return;
            auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id);
            if (!cosave::IsStrayPreview(saves::Placed(), id, ref && PreviewForm(ref), g_running.has_value())) {
                logger::info("Placing: this save was written while placing; its preview {:08X} is {}", id, ref ? "kept (not a stray preview)" : "gone already");
                return;
            }
            Remove(ref, "the placing preview this save was written with");
        });
    }

    void Install()
    {
        static Sinks sinks;
        if (auto* input = RE::BSInputDeviceManager::GetSingleton()) input->AddEventSink<RE::InputEvent*>(&sinks);
        if (auto* ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(&sinks);
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) events->AddEventSink<RE::TESActivateEvent>(&sinks);
        DovahHub::Timer::Shared().Every(std::chrono::milliseconds(100), Ticker, DovahHub::Timer::LogName("Keepsakes: placing"));
        logger::info("Placing: listening for Activate and Sneak while placing, and for activations of our objects");
    }
}
