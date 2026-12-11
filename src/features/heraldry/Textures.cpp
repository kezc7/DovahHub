#include "pch.h"
#include "Plugin.h"

#include "Textures.h"
#include "GameThread.h"
#include "Feature.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <thread>

#include "api/DovahHeraldry_API.h"
#include "core/ArmsStore.h"
#include "core/heraldry/Render.h"
#include "core/texture/Raster.h"

namespace dovah::Textures
{
    namespace
    {
        constexpr std::string_view kFolder = "textures\\DovahHeraldry\\arms";  // under Data; the game's own path form
        constexpr int              kSize = 1024;
        constexpr auto             kQuiet = std::chrono::milliseconds(800);  // wait this long after the last edit

        constexpr std::size_t      kKinds = static_cast<std::size_t>(Kind::kCount);
        constexpr std::string_view kFinish[kKinds] = { "cloth", "painted", "cape", "barding", "tabard" };  // as GetArmsTexture and kMsgTextureReady name them

        // DHR-82: the cloth is woven, its colours dyed into the threads; the shield's face is painted, so plain. The
        // banners' weave is canvas, coarse and deep, at the scale of their canvas_n.dds; the worn cloth's a fine linen at
        // linen_n.dds's. Each matches its normal map's thread count, so the shading and the dye agree.
        const texture::Weave* WeaveFor(Kind a_kind)
        {
            static const texture::Weave canvas{ 128, 0.10 };
            static const texture::Weave linen{ 170, 0.06 };
            switch (a_kind) {
            case Kind::Painted: return nullptr;
            case Kind::Cloth: return &canvas;
            default: return &linen;
            }
        }

        // DHR-101: the Weathered finish wears the textures, each kind as it is made: the shield's face chipped at its rim
        // and scratched, the cloth faded at its edges (the tabard's and the barding's two panels each at their own). An
        // atomic, as a texture is named on the game thread and drawn on the worker.
        std::atomic_bool g_worn = false;
        const texture::Wear* WearFor(Kind a_kind, bool a_worn)
        {
            if (!a_worn) return nullptr;
            static const texture::Wear shield{ texture::Wear::Kind::Shield, 1, heraldry::ShieldFaceMask() };
            static const texture::Wear one{ texture::Wear::Kind::Cloth, 1, {} };
            static const texture::Wear two{ texture::Wear::Kind::Cloth, 2, {} };
            switch (a_kind) {
            case Kind::Painted: return &shield;
            case Kind::Barding:
            case Kind::Tabard: return &two;
            default: return &one;
            }
        }
        bool Worn() { return g_worn.load(); }

        struct Job
        {
            std::string name, svg;
            bool        worn = false;  // DHR-101
        };

        // one per actor and kind
        struct Slot
        {
            std::optional<Job> job;      // the newest drawing to write
            std::string        wanted;   // the file the design needs
            std::string        current;  // the file that is written and announced
        };
        using Key = std::pair<std::string, Kind>;

        // on the heap and never freed: the worker is detached and may outlive static destruction at exit
        struct State
        {
            std::mutex                                                                         lock;
            std::condition_variable                                                            wake;
            std::map<Key, Slot>                                                                slots;
            std::vector<std::function<void(const std::string&, Kind, const std::string&)>> listeners;  // game thread only
        };
        State& S()
        {
            static auto* state = new State;
            return *state;
        }

        std::filesystem::path Folder() { return std::filesystem::current_path() / "Data" / std::filesystem::path(kFolder); }
        std::string           GamePath(const std::string& a_name) { return std::string(kFolder) + "\\" + a_name; }

        bool WriteFile(const std::filesystem::path& a_path, const std::vector<std::uint8_t>& a_data)
        {
            std::error_code ec;
            std::filesystem::create_directories(a_path.parent_path(), ec);
            auto tmp = a_path;  // DHR-74: the path itself, never text in the system's code page
            tmp += ".tmp";
            {
                std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                out.write(reinterpret_cast<const char*>(a_data.data()), static_cast<std::streamsize>(a_data.size()));
                if (!out) return false;
            }
            std::filesystem::rename(tmp, a_path, ec);
            if (!ec) return true;
            std::error_code left;
            std::filesystem::remove(tmp, left);  // DHR-84: nothing half done left behind
            return false;
        }

        // every texture but the current and wanted ones of each actor and kind: earlier designs, and other saves'
        // (drawn again when those load)
        void Cleanup()
        {
            std::vector<std::string> keep;
            {
                auto&            s = S();
                std::scoped_lock lock(s.lock);
                // DHR-84: and a wanted one's .tmp, which the worker may be writing while another kind is announced
                for (const auto& [_, slot] : s.slots) keep.insert(keep.end(), { slot.current, slot.wanted, slot.wanted + ".tmp" });
            }
            std::error_code ec;
            int             removed = 0;
            for (const auto& entry : std::filesystem::directory_iterator(Folder(), ec)) {
                const auto name = PathText(entry.path().filename());
                if (std::ranges::find(keep, name) != keep.end() || !(name.ends_with(".dds") || name.ends_with(".tmp"))) continue;
                if (std::filesystem::remove(entry.path(), ec)) ++removed;
            }
            if (removed) logger::info("textures: removed {} old file{}", removed, removed == 1 ? "" : "s");
        }

        // game thread: its listeners dress 3D
        void Announce(const Key& a_key, const std::string& a_name)
        {
            GameThread::Note("announcing a new texture");
            auto& s = S();
            {
                std::scoped_lock lock(s.lock);
                const auto       it = s.slots.find(a_key);
                if (it == s.slots.end() || it->second.wanted != a_name) return;  // changed again meanwhile; its own follows
                it->second.current = a_name;
            }
            Cleanup();
            const auto& [actor, kind] = a_key;
            const auto path = GamePath(a_name);
            const auto finish = kFinish[static_cast<std::size_t>(kind)];
            logger::info("textures: ready {} ({}{})", path, finish, actor == "player" ? std::string() : ", " + actor);
            std::string json = R"({"actor":")" + JsonEscape(actor) + R"(","finish":")" + std::string(finish) + R"(","path":")";
            for (const char c : path) json += c == '\\' ? std::string("\\\\") : std::string(1, c);
            json += "\"}";
            if (auto* messaging = SKSE::GetMessagingInterface())
                messaging->Dispatch(DOVAHHERALDRY_API::kMsgTextureReady, json.data(), static_cast<std::uint32_t>(json.size() + 1), nullptr);
            dovah::Herald::Feature::TextureReady(json);  // DHUB-217: Keepsakes, in this DLL, doesn't hear the message above
            for (const auto& listener : s.listeners) listener(actor, kind, path);
        }

        // the names of the jobs waiting, to see whether a newer drawing came while waiting
        std::string Waiting(const State& a_s)
        {
            std::string out;
            for (const auto& [_, slot] : a_s.slots) out += (slot.job ? slot.job->name : std::string()) + "|";
            return out;
        }

        bool AnyJob(const State& a_s)
        {
            return std::ranges::any_of(a_s.slots, [](const auto& a_slot) { return a_slot.second.job.has_value(); });
        }

        // DHR-84: a drawing that failed is no longer on its way: the slot wants what it shows, so the next refresh with the
        // same design draws it again (it was skipped as already wanted, and the design stayed blank until it changed)
        void Failed(const Key& a_key, const std::string& a_name)
        {
            auto&            s = S();
            std::scoped_lock lock(s.lock);
            if (const auto it = s.slots.find(a_key); it != s.slots.end() && it->second.wanted == a_name) it->second.wanted = it->second.current;
        }

        void Draw(const Key& a_key, const Job& a_job)
        {
            const auto t0 = std::chrono::steady_clock::now();
            const auto dds = texture::SvgToDds(a_job.svg, kSize, WeaveFor(a_key.second), WearFor(a_key.second, a_job.worn));
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
            if (dds.empty()) {
                logger::error("textures: lunasvg could not draw the design ({} bytes of SVG)", a_job.svg.size());
                Failed(a_key, a_job.name);
                return;
            }
            if (!WriteFile(Folder() / a_job.name, dds)) {
                logger::error("textures: could not write {}; it is drawn again on the next change", PathText(Folder() / a_job.name));
                Failed(a_key, a_job.name);
                return;
            }
            logger::info("textures: wrote {} ({}, {} KB, {} ms)", a_job.name, kFinish[static_cast<std::size_t>(a_key.second)], dds.size() / 1024, ms);
            GameThread::Defer("announcing a new texture", [a_key, name = a_job.name] { Announce(a_key, name); });
        }

        void Work()
        {
            auto& s = S();
            for (;;) {
                std::vector<std::pair<Key, Job>> jobs;
                {
                    std::unique_lock lock(s.lock);
                    s.wake.wait(lock, [&] { return AnyJob(s); });
                    // edits come in bursts (a layer being dragged): wait until no newer drawing has come for kQuiet
                    for (;;) {
                        const auto seen = Waiting(s);
                        const bool newer = s.wake.wait_for(lock, kQuiet, [&] { return Waiting(s) != seen; });
                        if (!newer || !AnyJob(s)) break;
                    }
                    for (auto& [key, slot] : s.slots) {
                        if (!slot.job) continue;
                        jobs.emplace_back(key, std::move(*slot.job));
                        slot.job.reset();
                    }
                }
                // DHUB-233: this thread is detached, so nothing thrown in a drawing (memory for a 1024 x 1024 image, say)
                // may leave it: that would end the game. The texture is marked failed instead, as a bad drawing is.
                for (auto& [key, job] : jobs) {
                    try {
                        Draw(key, job);
                    } catch (const std::exception& e) {
                        logger::error("textures: {} could not be drawn ({})", job.name, e.what());
                        Failed(key, job.name);
                    } catch (...) {
                        logger::error("textures: {} could not be drawn", job.name);
                        Failed(key, job.name);
                    }
                }
            }
        }
    }

    void Init()
    {
        std::error_code ec;
        std::filesystem::create_directories(Folder(), ec);
        std::thread(Work).detach();
        logger::info("textures: folder {}", PathText(Folder()));
    }

    void Refresh(std::string_view a_actor, Kind a_kind, const std::optional<std::string>& a_svg)
    {
        auto&     s = S();
        const Key key{ std::string(a_actor), a_kind };
        if (!a_svg) {
            std::scoped_lock lock(s.lock);
            s.slots.erase(key);
            return;
        }
        const bool worn = Worn();
        const auto name = texture::TextureFileName(*a_svg, kSize, WeaveFor(a_kind), WearFor(a_kind, worn));
        {
            std::scoped_lock lock(s.lock);
            auto&            slot = s.slots[key];
            if (name == slot.wanted) return;  // already current, or on its way
            slot.wanted = name;
        }
        std::error_code ec;
        if (std::filesystem::exists(Folder() / name, ec)) {
            GameThread::Run("announcing a new texture", [key, name] { Announce(key, name); });
            return;
        }
        {
            std::scoped_lock lock(s.lock);
            s.slots[key].job = Job{ name, *a_svg, worn };
        }
        s.wake.notify_one();
    }

    void Clear()
    {
        auto&            s = S();
        std::scoped_lock lock(s.lock);
        s.slots.clear();
    }

    std::optional<std::string> Current(std::string_view a_actor, Kind a_kind)
    {
        auto&            s = S();
        std::scoped_lock lock(s.lock);
        const auto       it = s.slots.find(Key{ std::string(a_actor), a_kind });
        if (it == s.slots.end() || it->second.current.empty() || it->second.current != it->second.wanted) return std::nullopt;
        return GamePath(it->second.current);
    }

    void SetWorn(bool a_worn) { g_worn = a_worn; }

    std::string           PathFor(std::string_view a_svg, Kind a_kind) { return GamePath(texture::TextureFileName(a_svg, kSize, WeaveFor(a_kind), WearFor(a_kind, Worn()))); }
    std::filesystem::path FileOf(std::string_view a_gamePath) { return std::filesystem::current_path() / "Data" / std::filesystem::path(std::string(a_gamePath)); }
    int                   Size() { return kSize; }

    void OnReady(std::function<void(const std::string&, Kind, const std::string&)> a_listener) { S().listeners.push_back(std::move(a_listener)); }
}
