#include "pch.h"
#include "SelfTestHost.h"

#include "GameThread.h"
#include "ModuleHost.h"
#include "PageFolders.h"
#include "PictureMove.h"
#include "third_party/nlohmann/json.hpp"
#include "JsonRead.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <thread>

#include <psapi.h>

// DHUB-74: DovahHub's own self-test, the first turn of every run. Each step reads the game's state back after it acts:
//   thread, pump        the run starts on the frame thread; a job posted from a worker thread runs there
//   theme, language     (the page) a module page gets the open theme through the kit's --dv-* tokens, and DovahHub's language
//   preview.*           a vanilla horse built from records, with a coat override, shown, captured to a PNG and released
//   preview.cycle       (DHUB-77) twelve more looks built, shown and released: no more than 8 are kept, the rest let go
//   tabs.*              (the page) every tab with a 3D preview opens, draws and closes; nothing is drawn over Settings after
//   loadouts.*, ledger.record, atlas.*, now.snapshot, remote.devices, api
//                       (0.99.0) each new record reads back the same, one DovahWheel slice per loadout, GetMapPinsJson
//                       answers, the Now snapshot builds, the paired devices read, and the API says what it serves
//   atlas.pan, ledger.page  (the page) the Map pans smoothly with its layers on; the Ledger opens and draws
// Game thread throughout; every wait is a frame-by-frame check, so the game keeps running.
namespace DovahHub::SelfTestChecks
{
    namespace
    {
        using Json = nlohmann::json;
        using SelfTest::Outcome;

        constexpr const char* kModule = "dovahhub";
        constexpr const char* kStage = "selftest-stage";  // Settings > Diagnostics' preview box
        // A texture every Skyrim install has, unlike any horse coat, so the swap is plain in the capture.
        constexpr std::string_view kCoat = "textures\\actors\\character\\male\\malebody_1.dds";
        constexpr std::uint32_t kCaptureSide = 128;

        struct State
        {
            std::uint64_t turn = 0;
            std::string lang;
            std::uint32_t handle = 0;
            std::uint64_t ticket = 0;
            std::string pageToken;
            std::string horseKey;  // the vanilla horse preview.records found
            std::function<void(const Json&)> onPage;
        };
        State g;  // game thread

        std::int64_t Now()
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        bool Live(std::uint64_t a_turn) { return a_turn && g.turn == a_turn && SelfTestHost::HostTurn() == a_turn; }

        void Step(std::string_view a_step, Outcome a_outcome, std::string_view a_detail) { SelfTestHost::ReportHost(a_step, a_outcome, a_detail); }

        const char* ResultName(DOVAHHUB_API::Result a_result)
        {
            switch (a_result) {
            case DOVAHHUB_API::Result::Ok: return "Ok";
            case DOVAHHUB_API::Result::InvalidArgument: return "InvalidArgument";
            case DOVAHHUB_API::Result::NotReady: return "NotReady";
            case DOVAHHUB_API::Result::Busy: return "Busy";
            case DOVAHHUB_API::Result::NotFound: return "NotFound";
            case DOVAHHUB_API::Result::NoSave: return "NoSave";
            case DOVAHHUB_API::Result::Refused: return "Refused";
            default: return "?";
            }
        }

        // Checks a_ready every 100 ms (on the game thread) until it's true or a_ms have passed, then a_then(true/false). Dropped when the turn ended.
        struct Waiter
        {
            std::uint64_t turn = 0;
            std::int64_t deadline = 0;
            std::function<bool()> ready;
            std::function<void(bool)> then;
        };
        void Poll(const std::shared_ptr<Waiter>& a_wait)
        {
            if (!Live(a_wait->turn)) return;
            if (a_wait->ready()) {
                a_wait->then(true);
            } else if (Now() >= a_wait->deadline) {
                a_wait->then(false);
            } else {
                GameThread::After(std::chrono::milliseconds(100), [a_wait]() { Poll(a_wait); });
            }
        }
        void WaitFor(std::uint64_t a_turn, std::int64_t a_ms, std::function<bool()> a_ready, std::function<void(bool)> a_then)
        {
            auto wait = std::make_shared<Waiter>(Waiter{ a_turn, Now() + a_ms, std::move(a_ready), std::move(a_then) });
            GameThread::Defer([wait]() { Poll(wait); });
        }

        // Asks the page to run one of its checks; a_then gets its reply, or null after a_ms.
        void AskPage(std::uint64_t a_turn, const char* a_kind, std::int64_t a_ms, std::function<void(const Json&)> a_then)
        {
            g.pageToken = std::format("st{}-{}-{}", a_turn, a_kind, Now());
            auto answered = std::make_shared<bool>(false);
            auto reply = std::make_shared<Json>();
            g.onPage = [answered, reply](const Json& a_reply) { *reply = a_reply; *answered = true; };
            const Json ask{ { "token", g.pageToken }, { "kind", a_kind }, { "lang", g.lang } };
            Core::RunScript("window.dovahhubSelfTestAsk ? window.dovahhubSelfTestAsk(" + ask.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ") : 0;");
            WaitFor(a_turn, a_ms, [answered]() { return *answered; }, [a_then = std::move(a_then), reply](bool a_ok) {
                g.onPage = nullptr;
                a_then(a_ok ? *reply : Json());
            });
        }

        // The page's steps, as it reported them ({"steps":[{"step","result","detail"}]}).
        void ReportPageSteps(const Json& a_reply, std::initializer_list<const char*> a_expected, const char* a_why)
        {
            const auto steps = a_reply.is_object() ? a_reply.find("steps") : Json::const_iterator{};
            if (!a_reply.is_object() || steps == a_reply.end() || !steps->is_array()) {
                for (const auto* step : a_expected) Step(step, Outcome::Fail, a_why);
                return;
            }
            for (const auto& item : *steps) {
                if (!item.is_object() || !item.contains("step") || !item["step"].is_string()) continue;
                const auto result = DovahHub::JsonRead::Value(item, "result", std::string("fail"));
                Step(item["step"].get<std::string>(), result == "pass" ? Outcome::Pass : result == "skip" ? Outcome::Skip : Outcome::Fail,
                     DovahHub::JsonRead::Value(item, "detail", std::string()));
            }
        }

        // PNG width and height from its IHDR; 0 x 0 when it isn't one.
        std::pair<std::uint32_t, std::uint32_t> PngSize(const std::filesystem::path& a_path)
        {
            std::ifstream file(a_path, std::ios::binary);
            unsigned char head[24]{};
            if (!file.read(reinterpret_cast<char*>(head), sizeof(head)) || head[0] != 0x89 || head[1] != 'P' || head[12] != 'I' || head[15] != 'R') return { 0, 0 };
            const auto be = [&](int at) { return (std::uint32_t(head[at]) << 24) | (std::uint32_t(head[at + 1]) << 16) | (std::uint32_t(head[at + 2]) << 8) | head[at + 3]; };
            return { be(16), be(20) };
        }

        void Done(std::uint64_t a_turn)
        {
            if (!Live(a_turn)) return;
            g.turn = 0;
            g.onPage = nullptr;
            SelfTestHost::FinishHost();
        }

        // ---- 0.100.0: the Wardrobe (DHUB-116, 117, 120). Each stage reports, then the next runs 1.5 s later so the
        // equips have settled; the last puts the test follower back as they were. ----
        // ---- 0.99.9: People's roles, quest people, Find Item, and Track on map hiding and restoring other quests'
        // markers (DHUB-125). Each stage reports; the next runs 1.5 s later, once the script engine has run the quest calls. ----
        void People(std::uint64_t a_turn, int a_stage)
        {
            if (!Live(a_turn)) return;
            const auto reply = Json::parse(Core::SelfTestPeopleJson(a_stage), nullptr, false);
            ReportPageSteps(reply, {}, "");
            if (!reply.is_object() || !DovahHub::JsonRead::Value(reply, "more", false) || a_stage >= 2) {
                Done(a_turn);
                return;
            }
            WaitFor(a_turn, 1500, []() { return false; }, [a_turn, a_stage](bool) { People(a_turn, a_stage + 1); });
        }

        void Wardrobe(std::uint64_t a_turn, int a_stage)
        {
            if (!Live(a_turn)) return;
            const auto reply = Json::parse(Core::SelfTestWardrobeJson(a_stage), nullptr, false);
            ReportPageSteps(reply, {}, "");
            if (!reply.is_object() || !DovahHub::JsonRead::Value(reply, "more", false) || a_stage >= 3) {
                People(a_turn, 0);
                return;
            }
            WaitFor(a_turn, 1500, []() { return false; }, [a_turn, a_stage](bool) { Wardrobe(a_turn, a_stage + 1); });
        }

        // ---- 0.99.0: loadouts, the Ledger, the Map's layers, Now and paired devices; then the Map pan and the Ledger page ----
        void Features(std::uint64_t a_turn)
        {
            if (!Live(a_turn)) return;
            ReportPageSteps(Json::parse(Core::SelfTestFeaturesJson(), nullptr, false), { "features" }, "the 0.99.0 checks didn't answer");
            if (!ModuleHost::IsOpen()) {
                Step("atlas.pan", Outcome::Skip, "DovahHub isn't open");
                Step("ledger.page", Outcome::Skip, "DovahHub isn't open");
                Step("people.place.known", Outcome::Skip, "DovahHub isn't open");
                Step("people.place.unknown", Outcome::Skip, "DovahHub isn't open");
                Wardrobe(a_turn, 0);
                return;
            }
            AskPage(a_turn, "features", 40000, [a_turn](const Json& a_reply) {
                if (!Live(a_turn)) return;
                ReportPageSteps(a_reply, { "atlas.pan", "ledger.page" }, "the page didn't answer within 40 s");
                // DHUB-121: People's Location picture: a map crop for a known place, no picture for an unknown one.
                AskPage(a_turn, "place", 15000, [a_turn](const Json& a_place) {
                    if (!Live(a_turn)) return;
                    ReportPageSteps(a_place, { "people.place.known", "people.place.unknown" }, "the page didn't answer within 15 s");
                    Wardrobe(a_turn, 0);
                });
            });
        }

        // ---- tabs: the page opens each tab with a 3D preview, waits for it, and comes back to Settings ----
        void Tabs(std::uint64_t a_turn)
        {
            if (!Live(a_turn)) return;
            if (!ModuleHost::IsOpen()) {
                Step("tabs", Outcome::Skip, "DovahHub isn't open");
                Features(a_turn);
                return;
            }
            AskPage(a_turn, "tabs", 100000, [a_turn](const Json& a_reply) {
                if (!Live(a_turn)) return;
                ReportPageSteps(a_reply, { "tabs" }, "the page didn't answer within 100 s");
                // DHUB-112: leaving Character, Companions or Wardrobe hides the person and keeps the copy for a quick return
                // (culled, not drawn). What must not happen is a preview still drawn over Settings.
                WaitFor(a_turn, 3000, []() { return !Core::ReadSelfTestSurface(0, {}).onScreen; }, [a_turn](bool a_clear) {
                    const bool kept = Core::ReadSelfTestSurface(0, {}).anyShown;
                    Step("tabs.leave", a_clear ? Outcome::Pass : Outcome::Fail,
                         !a_clear ? "back on Settings, but a preview is still drawn on screen after 3 s"
                         : kept   ? "back on Settings, nothing is drawn; the last tab's copy is kept hidden for a quick return"
                                  : "back on Settings, nothing is left on the 3D surface");
                    Features(a_turn);
                });
            });
        }

        // ---- preview.cycle (DHUB-77): looks built from records past the 8 kept per module are let go once unused ----
        constexpr int kCycleLooks = 12;

        std::uint64_t PrivateBytes()
        {
            PROCESS_MEMORY_COUNTERS_EX counters{};
            counters.cb = sizeof(counters);
            return K32GetProcessMemoryInfo(::GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)) ?
                       counters.PrivateUsage : 0;
        }

        struct CycleRun
        {
            std::size_t releasedBefore = 0;
            std::uint64_t memoryBefore = 0;
            int drawn = 0;
            std::string trouble;  // the first look that didn't build, show or release
        };

        void CycleLook(std::uint64_t a_turn, int a_index, std::shared_ptr<CycleRun> a_run)
        {
            if (!Live(a_turn)) return;
            if (a_index == kCycleLooks) {
                // The last released looks wait out the release delay; then nothing should be queued.
                WaitFor(a_turn, 4000, []() { return Core::RecordCopyStats(kModule).queued == 0; }, [a_turn, a_run](bool) {
                    const auto stats = Core::RecordCopyStats(kModule);
                    const auto released = stats.released - a_run->releasedBefore;
                    const auto memoryAfter = PrivateBytes();
                    const double grown = (static_cast<double>(memoryAfter) - static_cast<double>(a_run->memoryBefore)) / (1024.0 * 1024.0);
                    const auto counts = std::format("{} looks drawn; {} kept for reuse (most {}), {} let go, {} waiting; private memory {:+.0f} MB", a_run->drawn,
                                                    stats.held, DovahHub::PreviewLifetime::kKeptPerModule, released, stats.queued, grown);
                    if (stats.retained > 0) {
                        Step("preview.cycle", Outcome::Skip, std::format("{} copies share skin data with the game's model cache, so DovahHub keeps them for "
                                                                         "the session (safe, but not freed); {}", stats.retained, counts));
                    } else {
                        const bool ok = a_run->trouble.empty() && stats.held <= DovahHub::PreviewLifetime::kKeptPerModule && stats.queued == 0 && released > 0;
                        Step("preview.cycle", ok ? Outcome::Pass : Outcome::Fail, a_run->trouble.empty() ? counts : a_run->trouble + "; " + counts);
                    }
                    Tabs(a_turn);
                });
                return;
            }
            // A different look each time (an override that matches no shape), so each is a new copy.
            const Json spec{ { "base", g.horseKey },
                             { "overrides", Json::array({ Json{ { "match", std::format("dovahhub-selftest-cycle-{}", a_index) }, { "diffuse", std::string(kCoat) } } }) } };
            std::uint32_t handle = 0;
            const auto requested = Core::RequestPreview(kModule, spec.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).c_str(), &handle);
            const auto shown = requested == DOVAHHUB_API::Result::Ok ? Core::ShowPreview(handle, kStage) : requested;
            if (shown != DOVAHHUB_API::Result::Ok) {
                if (a_run->trouble.empty()) a_run->trouble = std::format("look {}: {}", a_index + 1, ResultName(shown));
                if (handle) Core::ReleasePreview(handle);
                CycleLook(a_turn, a_index + 1, a_run);
                return;
            }
            WaitFor(a_turn, 8000, [handle]() { const auto s = Core::ReadSelfTestSurface(handle, {}); return s.ready || s.failed; }, [a_turn, a_index, a_run, handle](bool) {
                if (Core::ReadSelfTestSurface(handle, {}).ready) {
                    ++a_run->drawn;
                } else if (a_run->trouble.empty()) {
                    a_run->trouble = std::format("look {} wasn't drawn within 8 s", a_index + 1);
                }
                Core::ReleasePreview(handle);
                WaitFor(a_turn, 2000, [handle]() { return !Core::ReadSelfTestSurface(handle, {}).shown; },
                        [a_turn, a_index, a_run](bool) { CycleLook(a_turn, a_index + 1, a_run); });
            });
        }

        void Cycle(std::uint64_t a_turn)
        {
            if (!Live(a_turn)) return;
            if (g.horseKey.empty() || !ModuleHost::IsOpen()) {
                Step("preview.cycle", Outcome::Skip, g.horseKey.empty() ? "no horse to build" : "DovahHub isn't open");
                Tabs(a_turn);
                return;
            }
            auto run = std::make_shared<CycleRun>();
            run->releasedBefore = Core::RecordCopyStats(kModule).released;
            run->memoryBefore = PrivateBytes();
            CycleLook(a_turn, 0, run);
        }

        // ---- preview: a vanilla horse built from records, its coat swapped, shown, captured and released ----
        void Release(std::uint64_t a_turn)
        {
            const auto handle = g.handle;
            const auto result = Core::ReleasePreview(handle);
            if (result != DOVAHHUB_API::Result::Ok) {
                Step("preview.release", Outcome::Fail, std::format("ReleasePreview answered {}", ResultName(result)));
                Cycle(a_turn);
                return;
            }
            WaitFor(a_turn, 3000, [handle]() { return !Core::ReadSelfTestSurface(handle, {}).shown; }, [a_turn, handle](bool a_gone) {
                const bool dropped = Core::ShowPreview(handle, kStage) == DOVAHHUB_API::Result::NotFound;
                Step("preview.release", a_gone && dropped ? Outcome::Pass : Outcome::Fail,
                     a_gone && dropped ? "off the surface, and the handle is gone"
                                       : std::format("{}{}", a_gone ? "" : "still on the surface after 3 s; ", dropped ? "" : "the handle still answers"));
                Cycle(a_turn);
            });
        }

        void Capture(std::uint64_t a_turn)
        {
            std::uint64_t ticket = 0;
            const auto result = Core::CapturePreview(g.handle, kCaptureSide, kCaptureSide, &ticket);
            if (result != DOVAHHUB_API::Result::Ok) {
                Step("preview.capture", Outcome::Fail, std::format("CapturePreview answered {}", ResultName(result)));
                Release(a_turn);
                return;
            }
            g.ticket = ticket;
            WaitFor(a_turn, 20000, [ticket]() { return Core::CaptureStatus(ticket) != DOVAHHUB_API::CaptureStatus::Pending; }, [a_turn, ticket](bool) {
                const auto status = Core::CaptureStatus(ticket);
                if (status != DOVAHHUB_API::CaptureStatus::Saved) {
                    const auto why = Core::CaptureReason(ticket);
                    Step("preview.capture", Outcome::Fail, status == DOVAHHUB_API::CaptureStatus::Pending ? std::string("not saved within 20 s")
                                                           : why.empty() ? std::string("the capture failed") : "the capture failed: " + why);
                    Release(a_turn);
                    return;
                }
                const std::string relative = Core::CapturePath(ticket);
                const auto path = Core::CaptureFile(ticket);  // DHUB-240: SKSE/Plugins/DovahHub/pictures/modules/dovahhub
                std::error_code error;
                const auto bytes = std::filesystem::exists(path, error) ? std::filesystem::file_size(path, error) : 0;
                const auto [width, height] = PngSize(path);
                // DHUB-240: never in the page folder, so nothing lands in Mod Organizer's overwrite/PrismaUI
                const bool inPictures = PictureMove::IsInside(path, PageFolders::GetPictureDirectory());
                const bool ok = bytes > 0 && width == kCaptureSide && height == kCaptureSide && inPictures;
                Step("preview.capture", ok ? Outcome::Pass : Outcome::Fail,
                     ok ? std::format("{} ({} x {}, {} bytes)", relative, width, height, bytes)
                        : std::format("{}: {}", relative, !inPictures ? "written outside SKSE/Plugins/DovahHub/pictures"
                                                         : bytes == 0 ? "no file" : std::format("{} x {}, not {} x {}", width, height, kCaptureSide, kCaptureSide)));
                Release(a_turn);
            });
        }

        void Show(std::uint64_t a_turn)
        {
            const auto handle = g.handle;
            const auto result = Core::ShowPreview(handle, kStage);
            if (result != DOVAHHUB_API::Result::Ok) {
                Step("preview.show", Outcome::Fail, std::format("ShowPreview answered {}", ResultName(result)));
                Step("preview.coat", Outcome::Skip, "not shown");
                Step("preview.capture", Outcome::Skip, "not shown");
                Release(a_turn);
                return;
            }
            WaitFor(a_turn, 15000, [handle]() { const auto s = Core::ReadSelfTestSurface(handle, kCoat); return s.ready || s.failed; }, [a_turn, handle](bool) {
                const auto surface = Core::ReadSelfTestSurface(handle, kCoat);
                if (!surface.ready) {
                    Step("preview.show", Outcome::Fail, surface.failed ? "the copy couldn't be drawn (DovahHub.log says why)"
                                                       : surface.shown ? "on the surface, but not drawn within 15 s" : "never reached the surface");
                    Step("preview.coat", Outcome::Skip, "not drawn");
                    Step("preview.capture", Outcome::Skip, "not drawn");
                    Release(a_turn);
                    return;
                }
                Step("preview.show", Outcome::Pass, std::format("drawn in #{}, {} shapes", kStage, surface.shapes));
                Step("preview.coat", surface.matching > 0 ? Outcome::Pass : Outcome::Fail,
                     surface.matching > 0 ? std::format("{} of {} shapes wear {}", surface.matching, surface.shapes, kCoat)
                                          : std::format("no shape wears {} ({} shapes)", kCoat, surface.shapes));
                // DHUB-112: a capture needs the box on screen; the page scrolls it into view. Up to 3 s, then capture anyway,
                // so a box that never shows fails with the capture's own reason.
                WaitFor(a_turn, 3000, [handle]() { return Core::ReadSelfTestSurface(handle, {}).onScreen; }, [a_turn](bool) { Capture(a_turn); });
            });
        }

        void Preview(std::uint64_t a_turn)
        {
            if (!Live(a_turn)) return;
            if (!Core::SaveReady()) {
                Step("preview", Outcome::Skip, "no save is loaded");
                Tabs(a_turn);
                return;
            }
            if (!ModuleHost::IsOpen()) {
                Step("preview", Outcome::Skip, "DovahHub isn't open, so there's nowhere to show it");
                Tabs(a_turn);
                return;
            }
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* race = data ? data->LookupForm<RE::TESRace>(0x131FD, "Skyrim.esm") : nullptr;
            RE::TESNPC* horse = nullptr;
            if (race) {
                for (auto* npc : data->GetFormArray<RE::TESNPC>()) {
                    const auto* file = npc ? npc->GetFile(0) : nullptr;
                    if (npc && npc->race == race && file && std::string_view(file->fileName) == "Skyrim.esm") {
                        horse = npc;
                        break;
                    }
                }
            }
            if (!horse) {
                Step("preview.records", Outcome::Fail, race ? "no horse in Skyrim.esm uses HorseRace" : "HorseRace (Skyrim.esm|0x131FD) isn't in the load order");
                Tabs(a_turn);
                return;
            }
            const auto key = std::format("Skyrim.esm|0x{:X}", horse->GetFormID() & 0xFFFFFF);
            const char* name = horse->GetName();
            Step("preview.records", Outcome::Pass, std::format("{} ({}), HorseRace", name && *name ? name : "a horse", key));
            g.horseKey = key;
            const Json spec{ { "base", key }, { "overrides", Json::array({ Json{ { "match", "actors\\horse" }, { "diffuse", std::string(kCoat) } } }) } };
            std::uint32_t handle = 0;
            const auto result = Core::RequestPreview(kModule, spec.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace).c_str(), &handle);
            if (result != DOVAHHUB_API::Result::Ok || !handle) {
                Step("preview.request", Outcome::Fail, std::format("RequestPreview answered {}", ResultName(result)));
                Tabs(a_turn);
                return;
            }
            g.handle = handle;
            Step("preview.request", Outcome::Pass, std::format("handle {}, built from records with a coat override", handle));
            Show(a_turn);
        }

        // ---- the page: the theme bridge and the language reach a module page ----
        void Page(std::uint64_t a_turn)
        {
            if (!Live(a_turn)) return;
            if (!ModuleHost::IsOpen()) {
                Step("theme", Outcome::Skip, "DovahHub isn't open");
                Step("language", Outcome::Skip, "DovahHub isn't open");
                Preview(a_turn);
                return;
            }
            AskPage(a_turn, "theme", 10000, [a_turn](const Json& a_reply) {
                if (!Live(a_turn)) return;
                ReportPageSteps(a_reply, { "theme", "language" }, "the page didn't answer within 10 s");
                Preview(a_turn);
            });
        }

        // ---- the pump: a job posted from a worker thread runs on the frame thread ----
        void Pump(std::uint64_t a_turn)
        {
            const auto frame = DovahGameThread::Id();
            const bool here = DovahGameThread::IsGameThread();
            Step("thread", here ? Outcome::Pass : Outcome::Fail,
                 here ? std::format("the run started on the frame thread ({})", frame)
                      : std::format("the run started on thread {}, not the frame thread ({})", ::GetCurrentThreadId(), frame));
            auto ran = std::make_shared<std::atomic_bool>(false);
            const auto posted = Now();
            std::thread([a_turn, ran, posted]() {
                const auto worker = ::GetCurrentThreadId();
                DovahGameThread::Post("self-test pump", [a_turn, ran, posted, worker]() {
                    ran->store(true);
                    if (!Live(a_turn)) return;
                    const auto id = ::GetCurrentThreadId();
                    const bool ok = DovahGameThread::IsGameThread() && id != worker && id == DovahGameThread::Id();
                    Step("pump", ok ? Outcome::Pass : Outcome::Fail,
                         std::format("posted from worker thread {}, ran on thread {} ({}) after {} ms{}", worker, id, ok ? "the frame thread" : "not the frame thread",
                                     Now() - posted, DovahGameThread::Pumping() ? "" : "; DovahHub's frame hook isn't installed, so SKSE's queue ran it"));
                    Page(a_turn);
                });
            }).detach();
            // Nothing else can watch for a pump that never runs: a worker thread reports it.
            std::thread([a_turn, ran]() {
                std::this_thread::sleep_for(std::chrono::seconds(10));
                if (!ran->load() && SelfTestHost::HostTurn() == a_turn) {
                    SelfTestHost::ReportHost("pump", Outcome::Fail, "a job posted from a worker thread hadn't run after 10 s");
                    SelfTestHost::FinishHost();
                }
            }).detach();
        }
    }

    void Start(std::uint64_t a_turn, const std::string& a_runJson)
    {
        const auto run = Json::parse(a_runJson, nullptr, false);
        g = State{};
        g.turn = a_turn;
        g.lang = run.is_object() ? DovahHub::JsonRead::Value(run, "lang", std::string("en")) : std::string("en");
        logger::info("DovahHub: self-test: DovahHub's own checks start");
        Pump(a_turn);
    }

    // From the page's listener: handled on the game thread, where the checks' state lives.
    void OnPage(const char* a_payload)
    {
        if (!a_payload) return;
        GameThread::Run([payload = std::string(a_payload, strnlen(a_payload, 64 * 1024))]() {
            const auto reply = Json::parse(payload, nullptr, false);
            if (!reply.is_object() || !g.onPage || DovahHub::JsonRead::Value(reply, "token", std::string()) != g.pageToken) return;
            const auto handler = g.onPage;
            handler(reply);
        });
    }
}
