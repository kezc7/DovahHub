#include "pch.h"
#include "JsonRead.h"
#include "GameThread.h"
#include "WorkQueue.h"
#include "Scrapbook.h"
#include "ScrapbookImage.h"
#include <d3d11_1.h>
#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <random>
#include <thread>

namespace DovahHub::Scrapbook
{
    namespace
    {
        using Json = nlohmann::json;
        constexpr const char* kMenuName = "DovahHubSnapshotMenu";
        constexpr std::size_t kMaxPhotos = 2048;
        constexpr std::uint32_t kWidth = 1280;
        constexpr int kTries = 30;  // two seconds apart: a minute to leave dialogue or a menu

        Helpers helpers;
        std::mutex mutex;
        std::map<std::uint64_t, std::string> photos;  // story event id -> file name
        std::string token;                            // this story's file prefix
        bool enabled = true;
        bool loadedRecord = false;
        std::atomic<bool> ready{ false };
        std::atomic<std::uint64_t> epoch{ 1 };

        // One picture at a time. Game thread arms it; the menu's PostDisplay
        // (render thread) copies the frame, then maps it on the next frame.
        enum Phase : int { Idle, Armed, Copied };
        // DHUB-179: the phase and the arming it belongs to in one word ((arming << 2) | phase). A shot given up and a new
        // one armed between the render thread's read and its swap left the phase Armed again, and the swap took the
        // older frame for the new shot; with the arming in the word, the swap fails instead.
        std::atomic<std::uint64_t> phaseWord{ Idle };
        int PhaseOf(std::uint64_t a_word) { return static_cast<int>(a_word & 3); }
        int PhaseNow() { return PhaseOf(phaseWord.load()); }
        void SetPhase(int a_phase)
        {
            auto word = phaseWord.load();
            while (!phaseWord.compare_exchange_weak(word, (word & ~std::uint64_t{ 3 }) | static_cast<std::uint64_t>(a_phase))) {
            }
        }
        std::atomic<std::int64_t> armedAt{ 0 };
        struct Shot { std::uint64_t eventId = 0, epoch = 0; std::string file; };
        Shot shot;  // set before arming, read on the render thread after
        ID3D11Texture2D* staging = nullptr;
        Frame::Order order = Frame::Order::RGBA;
        std::chrono::steady_clock::time_point lastShot{};

        std::int64_t NowMs()
        {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        void HideMenu()
        {
            DovahHub::GameThread::Defer([]() {
                if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(kMenuName, RE::UI_MESSAGE_TYPE::kHide, nullptr);
            });
        }

        void Fail(const char* why)
        {
            if (staging) { staging->Release(); staging = nullptr; }
            SetPhase(Idle);
            HideMenu();
            logger::warn("DovahHub: scrapbook picture skipped ({})", why);
        }

        void Finish(Frame frame, Shot taken)
        {
            // DHUB-193: on the shared disk workers; with too many waiting the shot isn't written, as a failed write.
            DovahHub::PostDiskWork([frame = std::move(frame), taken]() {
                std::uint32_t width = 0, height = 0;
                const auto bgr = Shrink(frame, kWidth, width, height);
                const auto folder = helpers.folder ? helpers.folder() / kFolder : std::filesystem::path{};
                std::error_code error;
                std::filesystem::create_directories(folder, error);
                const bool ok = !folder.empty() && WriteJpeg(folder / taken.file, bgr, width, height);
                DovahHub::GameThread::Defer([ok, taken, width, height]() {
                    if (!ok) { logger::warn("DovahHub: scrapbook picture {} not written", taken.file); return; }
                    if (taken.epoch != epoch.load()) {
                        // another save was loaded meanwhile: no save names this picture (DHUB-247), so it doesn't stay behind
                        std::error_code gone;
                        if (helpers.folder) std::filesystem::remove(helpers.folder() / kFolder / taken.file, gone);
                        return;
                    }
                    const std::lock_guard lock{ mutex };
                    if (photos.size() < kMaxPhotos) photos[taken.eventId] = taken.file;
                    logger::info("DovahHub: scrapbook picture {} ({} x {}) for story event {}", taken.file, width, height, taken.eventId);
                });
            }, [taken]() {
                DovahHub::GameThread::Defer([taken]() { logger::warn("DovahHub: scrapbook picture {} not written: too many pictures waiting", taken.file); });
            });
        }

        // Render thread.
        void RenderStep()
        {
            const auto word = phaseWord.load();
            const int now = PhaseOf(word);
            if (now == Idle) return;
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            auto* context = renderer ? reinterpret_cast<ID3D11DeviceContext*>(renderer->GetRuntimeData().context) : nullptr;
            auto* device = renderer ? reinterpret_cast<ID3D11Device*>(renderer->GetRuntimeData().forwarder) : nullptr;
            if (!context || !device) { Fail("no renderer"); return; }
            if (now == Armed) {
                ID3D11RenderTargetView* target = nullptr;
                context->OMGetRenderTargets(1, &target, nullptr);
                if (!target) { Fail("no frame bound"); return; }
                ID3D11Resource* resource = nullptr;
                target->GetResource(&resource);
                target->Release();
                ID3D11Texture2D* texture = nullptr;
                if (!resource || FAILED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture))) || !texture) {
                    if (resource) resource->Release();
                    Fail("frame is not a texture");
                    return;
                }
                D3D11_TEXTURE2D_DESC desc{};
                texture->GetDesc(&desc);
                const auto format = desc.Format;
                if (format == DXGI_FORMAT_R8G8B8A8_UNORM || format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB) order = Frame::Order::RGBA;
                else if (format == DXGI_FORMAT_B8G8R8A8_UNORM || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) order = Frame::Order::BGRA;
                else if (format == DXGI_FORMAT_R10G10B10A2_UNORM) order = Frame::Order::RGB10A2;
                else { texture->Release(); resource->Release(); Fail("unsupported frame format"); return; }
                if (desc.SampleDesc.Count != 1) { texture->Release(); resource->Release(); Fail("multisampled frame"); return; }
                D3D11_TEXTURE2D_DESC copy{};
                copy.Width = desc.Width; copy.Height = desc.Height; copy.MipLevels = 1; copy.ArraySize = 1; copy.Format = format;
                copy.SampleDesc.Count = 1; copy.Usage = D3D11_USAGE_STAGING; copy.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                if (FAILED(device->CreateTexture2D(&copy, nullptr, &staging)) || !staging) {
                    texture->Release(); resource->Release(); Fail("no staging texture"); return;
                }
                context->CopyResource(staging, resource);
                texture->Release();
                resource->Release();
                // Read it on the next frame, when the copy is done -- unless the game
                // thread gave this shot up meanwhile (only this thread owns staging).
                auto armed = word;  // the same arming that was read, or nothing
                if (!phaseWord.compare_exchange_strong(armed, (word & ~std::uint64_t{ 3 }) | Copied)) { staging->Release(); staging = nullptr; }
                return;
            }
            // Copied: read the pixels out and let a worker shrink and save them.
            D3D11_TEXTURE2D_DESC desc{};
            staging->GetDesc(&desc);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (FAILED(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) { Fail("frame could not be read"); return; }
            Frame frame;
            frame.width = desc.Width; frame.height = desc.Height; frame.pitch = desc.Width * 4; frame.order = order;
            frame.pixels.resize(static_cast<std::size_t>(frame.pitch) * frame.height);
            for (std::uint32_t y = 0; y < frame.height; ++y) {
                std::memcpy(frame.pixels.data() + static_cast<std::size_t>(y) * frame.pitch,
                    static_cast<const std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch, frame.pitch);
            }
            context->Unmap(staging, 0);
            staging->Release();
            staging = nullptr;
            const auto taken = shot;
            SetPhase(Idle);
            HideMenu();
            Finish(std::move(frame), taken);
        }

        class SnapshotMenu final : public RE::IMenu
        {
        public:
            SnapshotMenu()
            {
                // Depth 0 draws before the HUD and widgets, so they stay out of the picture.
                // No pausing, cursor or input.
                depthPriority = 0;
                menuFlags.set(RE::UI_MENU_FLAGS::kAllowSaving);
                inputContext = Context::kNone;
            }
            static RE::IMenu* Create() { return new SnapshotMenu(); }
            RE::UI_MESSAGE_RESULTS ProcessMessage(RE::UIMessage& a_message) override
            {
                switch (*a_message.type) {
                case RE::UI_MESSAGE_TYPE::kShow:
                case RE::UI_MESSAGE_TYPE::kHide:
                    return RE::UI_MESSAGE_RESULTS::kHandled;
                default:
                    return RE::UI_MESSAGE_RESULTS::kPassOn;
                }
            }
            void AdvanceMovie(float, std::uint32_t) override {}
            void PostDisplay() override { RenderStep(); }
        };

        bool Quiet()
        {
            auto* ui = RE::UI::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            return ui && player && player->Is3DLoaded() && !ui->GameIsPaused() &&
                !ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) && !ui->IsMenuOpen(RE::MainMenu::MENU_NAME) &&
                !ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME) && !(helpers.busy && helpers.busy());
        }

        void Later(std::uint64_t eventId, std::uint64_t boundary, int tries, int delayMs);

        // Game thread.
        void Attempt(std::uint64_t eventId, std::uint64_t boundary, int tries)
        {
            if (!ready.load() || boundary != epoch.load()) return;
            {
                const std::lock_guard lock{ mutex };
                if (!enabled || photos.count(eventId)) return;
            }
            // Give up on a shot that hasn't reached the render thread after 5 s. Only the render
            // thread touches the staging texture, so here we just move Armed back to Idle, or show
            // the menu again so a copied frame can finish.
            if (PhaseNow() != Idle && NowMs() - armedAt.load() > 5000) {
                auto armed = phaseWord.load();
                auto* queue = RE::UIMessageQueue::GetSingleton();
                if (PhaseOf(armed) == Armed && phaseWord.compare_exchange_strong(armed, (armed & ~std::uint64_t{ 3 }) | Idle)) {
                    if (queue) queue->AddMessage(kMenuName, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                } else if (queue) {
                    queue->AddMessage(kMenuName, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                    armedAt = NowMs();
                }
            }
            if (PhaseNow() != Idle || !Quiet()) {
                if (tries > 0) Later(eventId, boundary, tries - 1, 2000);
                return;
            }
            std::string file;
            {
                const std::lock_guard lock{ mutex };
                std::random_device random;
                if (token.empty()) token = std::format("{:08x}{:08x}", random(), random());
                // DHUB-247: a name of its own for each capture. The event id repeats in another timeline from an older
                // save (the same next id after the same reload point), so <token>-<id>.jpg let two saves share one file.
                file = std::format("{}-{}-{:08x}.jpg", token, eventId, random());
            }
            shot = { eventId, boundary, file };
            lastShot = std::chrono::steady_clock::now();
            armedAt = NowMs();
            phaseWord = (((phaseWord.load() >> 2) + 1) << 2) | Armed;  // a new arming
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(kMenuName, RE::UI_MESSAGE_TYPE::kShow, nullptr);
        }

        void Later(std::uint64_t eventId, std::uint64_t boundary, int tries, int delayMs)
        {
            DovahHub::GameThread::After(std::chrono::milliseconds(delayMs), [eventId, boundary, tries]() { Attempt(eventId, boundary, tries); });
        }
    }

    void Configure(Helpers value)
    {
        helpers = std::move(value);
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->Register(kMenuName, SnapshotMenu::Create);
            logger::info("DovahHub: scrapbook snapshot menu registered");
        }
    }

    void SetReady(bool value) { ready = value; }

    void Moment(std::uint64_t eventId, const std::string& kind)
    {
        // The big moments only. A dragon is pictured a little later, once it has fallen.
        // "module-photo": another mod's moment that asked for a picture (AddStoryEvent's photo).
        const bool wanted = kind == "dragon" || kind == "quest-complete" || kind == "discovery" || kind == "level" || kind == "marriage" || kind == "module-photo";
        if (!wanted || !ready.load()) return;
        {
            const std::lock_guard lock{ mutex };
            if (!enabled || photos.size() >= kMaxPhotos) return;
        }
        // At most one picture every 20 seconds, so a burst of events doesn't make a burst of pictures.
        if (std::chrono::steady_clock::now() - lastShot < std::chrono::seconds(20) && lastShot.time_since_epoch().count() != 0) return;
        lastShot = std::chrono::steady_clock::now();
        Later(eventId, epoch.load(), kTries, kind == "dragon" ? 2500 : 1000);
    }

    void Decorate(Json& snapshot)
    {
        const std::lock_guard lock{ mutex };
        if (photos.empty()) return;
        for (const char* list : { "rows", "latest", "related" }) {
            if (!snapshot.contains(list) || !snapshot[list].is_array()) continue;
            for (auto& row : snapshot[list]) {
                if (!row.is_object() || !row.contains("id") || !row["id"].is_number_unsigned()) continue;
                if (const auto it = photos.find(row["id"].get<std::uint64_t>()); it != photos.end()) row["photo"] = std::string(kFolder) + "/" + it->second;
                // A travel passage uses the last picture taken along the way.
                if (!row.contains("photo") && row.contains("ids") && row["ids"].is_array()) {
                    for (auto id = row["ids"].rbegin(); id != row["ids"].rend(); ++id) {
                        if (!id->is_number_unsigned()) continue;
                        if (const auto it = photos.find(id->get<std::uint64_t>()); it != photos.end()) { row["photo"] = std::string(kFolder) + "/" + it->second; break; }
                    }
                }
            }
        }
        // Newest picture, for the story cover.
        const auto& [id, file] = *photos.rbegin();
        snapshot["coverPhoto"] = { { "id", id }, { "photo", std::string(kFolder) + "/" + file } };
    }

    bool Enabled() { const std::lock_guard lock{ mutex }; return enabled; }
    void SetEnabled(bool on) { const std::lock_guard lock{ mutex }; enabled = on; }

    bool Remove(std::uint64_t eventId)
    {
        std::string file;
        {
            const std::lock_guard lock{ mutex };
            const auto it = photos.find(eventId);
            if (it == photos.end()) return false;
            file = it->second;
            photos.erase(it);
        }
        if (helpers.folder) {
            std::error_code error;
            std::filesystem::remove(helpers.folder() / kFolder / file, error);
        }
        return true;
    }

    void Save(SKSE::SerializationInterface* intfc)
    {
        const std::lock_guard lock{ mutex };
        Json list = Json::object();
        for (const auto& [id, file] : photos) list[std::to_string(id)] = file;
        const auto text = Json{ { "v", kVersion }, { "token", token }, { "enabled", enabled }, { "photos", std::move(list) } }.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        if (!intfc->OpenRecord(kRecord, kVersion) || !intfc->WriteRecordData(text.data(), static_cast<std::uint32_t>(text.size()))) {
            logger::error("DovahHub: scrapbook co-save write failed");
        }
    }

    void Load(SKSE::SerializationInterface* intfc, std::uint32_t version, std::uint32_t length)
    {
        if (version != kVersion || length > 512 * 1024) return;
        std::string text(length, '\0');
        if (intfc->ReadRecordData(text.data(), length) != length) return;
        const auto data = Json::parse(text, nullptr, false);
        const std::lock_guard lock{ mutex };
        if (loadedRecord || !data.is_object()) return;
        // DHUB-275: read into locals and kept only once the whole record has read; a bad record changes nothing (the
        // token and the on/off switch were kept from it before, with the photos cleared).
        try {
            auto readToken = DovahHub::JsonRead::Value(data, "token", std::string{});
            if (readToken.size() != 16 || readToken.find_first_not_of("0123456789abcdef") != std::string::npos) readToken.clear();
            const bool readEnabled = DovahHub::JsonRead::Value(data, "enabled", true);
            decltype(photos) readPhotos;
            const Json list = DovahHub::JsonRead::Value(data, "photos", Json::object());
            for (const auto& [id, file] : list.items()) {
                const auto name = file.get<std::string>();
                // Only names this code makes: <token>-<id>-<8 hex>.jpg, or <token>-<id>.jpg before DHUB-247.
                if (readPhotos.size() < kMaxPhotos && name.size() < 64 && name.ends_with(".jpg") && name.find_first_of("/\\:") == std::string::npos) {
                    readPhotos[std::stoull(id)] = name;
                }
            }
            token = std::move(readToken);
            enabled = readEnabled;
            photos = std::move(readPhotos);
            loadedRecord = true;
        } catch (const std::exception&) {
            logger::warn("DovahHub: invalid scrapbook co-save record ignored");
        }
    }

    std::string PlaythroughToken()
    {
        const std::lock_guard lock{ mutex };
        if (token.empty()) {
            std::random_device random;
            token = std::format("{:08x}{:08x}", random(), random());
        }
        return token;
    }

    void Revert()
    {
        ready = false;
        ++epoch;
        const std::lock_guard lock{ mutex };
        photos.clear();
        token.clear();
        enabled = true;
        loadedRecord = false;
    }
}
