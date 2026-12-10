#include "pch.h"
#include "Plugin.h"

#include "Textures.h"
#include "GameThread.h"

#include <chrono>
#include <condition_variable>
#include <map>
#include <thread>

#include "core/texture/Dds.h"
#include "core/texture/Parchment.h"

// After DovahHeraldry's src/plugin/Textures.cpp (same author and licence): the slots, the worker, the atomic write,
// the announce on the game thread and the cleanup are its; the drawing is a callback instead of an SVG.
namespace keepsakes::textures
{
    namespace
    {
        constexpr std::string_view kFolder = "textures\\DovahHubKeepsakes\\made";  // under Data; the game's own path form

        struct Job
        {
            std::string name;
            Draw        draw;
        };

        struct Slot
        {
            std::optional<Job> job;      // the newest drawing to write
            std::string        wanted;   // the file the slot needs
            std::string        current;  // the file that is written and announced
        };

        // on the heap and never freed: the worker is detached and may outlive static destruction at exit
        struct State
        {
            std::mutex                                                                   lock;
            std::condition_variable                                                      wake;
            std::map<std::string, Slot, std::less<>>                                     slots;
            std::vector<std::function<void(const std::string&, const std::string&)>> listeners;  // game thread only
        };
        State& S()
        {
            static auto* state = new State;
            return *state;
        }

        std::filesystem::path Folder() { return std::filesystem::current_path() / std::filesystem::path("Data\\" + std::string(kFolder)); }
        std::string           GamePath(const std::string& a_name) { return std::string(kFolder) + "\\" + a_name; }

        bool WriteFile(const std::filesystem::path& a_path, const std::vector<std::uint8_t>& a_data)
        {
            std::error_code ec;
            std::filesystem::create_directories(a_path.parent_path(), ec);
            const auto tmp = a_path.string() + ".tmp";
            {
                std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
                out.write(reinterpret_cast<const char*>(a_data.data()), static_cast<std::streamsize>(a_data.size()));
                if (!out) return false;
            }
            std::filesystem::rename(tmp, a_path, ec);
            return !ec;
        }

        // every file but the current and wanted ones of each slot: earlier drawings, removed objects, other saves'
        // (drawn again when those load)
        void Cleanup()
        {
            std::vector<std::string> keep;
            {
                auto&            s = S();
                std::scoped_lock lock(s.lock);
                // DKS-51: and the wanted file's .tmp, which the worker may be writing now (it is renamed when done)
                for (const auto& [_, slot] : s.slots) keep.insert(keep.end(), { slot.current, slot.wanted, slot.wanted + ".tmp" });
            }
            std::error_code ec;
            int             removed = 0;
            for (const auto& entry : std::filesystem::directory_iterator(Folder(), ec)) {
                const auto name = entry.path().filename().string();
                if (std::ranges::find(keep, name) != keep.end() || !(name.ends_with(".dds") || name.ends_with(".tmp"))) continue;
                if (std::filesystem::remove(entry.path(), ec)) ++removed;
            }
            if (removed) logger::info("Textures: removed {} old file{}", removed, removed == 1 ? "" : "s");
        }

        // game thread
        void Announce(const std::string& a_slot, const std::string& a_name)
        {
            auto& s = S();
            {
                std::scoped_lock lock(s.lock);
                const auto       it = s.slots.find(a_slot);
                if (it == s.slots.end() || it->second.wanted != a_name) return;  // changed again meanwhile; its own follows
                it->second.current = a_name;
            }
            Cleanup();
            const auto path = GamePath(a_name);
            logger::info("Textures: {} ready, {}", a_slot, path);
            for (const auto& listener : s.listeners) listener(a_slot, path);
        }

        void Work()
        {
            auto& s = S();
            for (;;) {
                std::vector<std::pair<std::string, Job>> jobs;
                {
                    std::unique_lock lock(s.lock);
                    s.wake.wait(lock, [&] { return std::ranges::any_of(s.slots, [](const auto& a) { return a.second.job.has_value(); }); });
                    for (auto& [key, slot] : s.slots) {
                        if (!slot.job) continue;
                        jobs.emplace_back(key, std::move(*slot.job));
                        slot.job.reset();
                    }
                }
                for (auto& [key, job] : jobs) {
                    const auto t0 = std::chrono::steady_clock::now();
                    std::vector<std::uint8_t> dds;
                    try {
                        const auto image = job.draw();
                        if (image.width > 0 && image.height > 0) dds = texture::EncodeDdsBC3(texture::MipChain(image));
                    } catch (const std::exception& e) {
                        logger::error("Textures: drawing {} failed: {}", key, e.what());
                    }
                    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
                    if (dds.empty()) {
                        logger::error("Textures: nothing drawn for {}", key);
                        continue;
                    }
                    if (!WriteFile(Folder() / job.name, dds)) {
                        logger::error("Textures: could not write {}", (Folder() / job.name).string());
                        continue;
                    }
                    logger::info("Textures: wrote {} for {} ({} KB, {} ms)", job.name, key, dds.size() / 1024, ms);
                    gamethread::Run("texture ready", [key, name = job.name] { Announce(key, name); });
                }
            }
        }
    }

    void Init()
    {
        std::error_code ec;
        std::filesystem::create_directories(Folder(), ec);
        std::thread(Work).detach();
        logger::info("Textures: folder {}", Folder().string());
    }

    void Want(std::string_view a_slot, std::string_view a_description, int a_width, int a_height, Draw a_draw)
    {
        auto&             s = S();
        const std::string key(a_slot);
        const auto        name = texture::TextureFileName(a_description, a_width, a_height);
        {
            std::scoped_lock lock(s.lock);
            auto&            slot = s.slots[key];
            if (name == slot.wanted) return;  // already current, or on its way
            slot.wanted = name;
        }
        std::error_code ec;
        if (std::filesystem::exists(Folder() / name, ec)) {
            Announce(key, name);
            return;
        }
        {
            std::scoped_lock lock(s.lock);
            s.slots[key].job = Job{ name, std::move(a_draw) };
        }
        s.wake.notify_one();
    }

    void Forget(std::string_view a_slot)
    {
        auto&            s = S();
        std::scoped_lock lock(s.lock);
        if (const auto it = s.slots.find(a_slot); it != s.slots.end()) s.slots.erase(it);
    }

    void Clear()
    {
        auto&            s = S();
        std::scoped_lock lock(s.lock);
        s.slots.clear();
    }

    std::optional<std::string> Current(std::string_view a_slot)
    {
        auto&            s = S();
        std::scoped_lock lock(s.lock);
        const auto       it = s.slots.find(a_slot);
        if (it == s.slots.end() || it->second.current.empty() || it->second.current != it->second.wanted) return std::nullopt;
        return GamePath(it->second.current);
    }

    void OnReady(std::function<void(const std::string&, const std::string&)> a_listener) { S().listeners.push_back(std::move(a_listener)); }
}
