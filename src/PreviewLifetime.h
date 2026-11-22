#pragma once
// DHUB-77: when a preview copy may be let go.
//
// Why freeing a copy crashed (0.95.2, crash-2026-11-03-02-32-54.log, and the DHUB-49 audit):
// - 0.95.2 evicted a full-body copy (a Clone() of an actor's live 3D) and dropped its last reference. The game's
//   teardown of that copy (105507 > 70288 > 70317 > 70755) crashed in the TBB allocator's free (scalable_aligned_free).
// - A copy of live 3D isn't always private. Clone() can leave a copied skin instance with the bones and
//   boneWorldTransforms arrays of the actor's own skin (a shallow copy), and leaves transforms in the actor's
//   flattened bone tree (BodySkin.cpp's RebindBodySkin finds and counts these "shared skin/array(s)"). When such a
//   copy is destroyed, its skin frees arrays the live actor still owns; the actor frees them again when its 3D
//   unloads. That is a double free in the game's allocator: a crash where it's freed, or a corrupted free list that
//   hangs a later allocation (the 6 Nov freeze showed a free list looping A > B > A in a block of 320-byte nodes).
// - 0.95.3 stopped freeing any copy, which removed the crash but meant every copy lived for the whole session, so
//   module previews had to be capped (2 loaded actors and 48 looks per module).
//
// What is safe to free, and how:
// - Copies of live 3D (body copies, live heads, a module's preview of a loaded actor) are still never freed: whether
//   one shares the actor's storage can change when the actor's 3D reloads, which DovahHub can't see in time.
// - Copies built from model files (records) share nothing with a live actor. FaceGeom heads, wigs and creature skins
//   built that way have been freed on every RemovePerson since before 0.95 with no crash tied to them. A copy built
//   from records is freed only when the build found no skin instance, skin array or shader property shared with the
//   model database it was cloned from ("private"); one that shares any is kept, as before.
// - It is let go on the game thread, from a timer, at least kReleaseDelayMs after it left the screen (so no frame
//   still draws it), and only while this cache is its last holder (its reference count is 1). Anything still
//   holding it (the 3D surface, a handle) postpones it.
// - Each module keeps its kKeptPerModule most recently used looks for reuse; older ones go when nothing uses them.
//
// No game types here (the copy is a template parameter), so tests/preview-lifetime.cpp checks the rules.
#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace DovahHub::PreviewLifetime
{
    inline constexpr std::size_t kKeptPerModule = 8;
    inline constexpr std::int64_t kReleaseDelayMs = 500;

    struct Stats
    {
        std::size_t held = 0;      // copies kept for reuse (all modules, or one)
        std::size_t retained = 0;  // of those, copies that share something and are never freed
        std::size_t queued = 0;    // waiting to be let go
        std::size_t released = 0;  // let go this session
    };

    // Copy: a reference-counted pointer (RE::NiPointer<RE::NiNode> in the game). Game thread only.
    template <class Copy>
    class Cache
    {
    public:
        // The copy for this look, or null. Using it makes it the most recently used.
        const Copy* Find(const std::string& a_key)
        {
            const auto it = _items.find(a_key);
            if (it == _items.end()) return nullptr;
            it->second.use = ++_clock;
            return &it->second.copy;
        }

        // a_private: the build found nothing shared, so it may be freed later. DHUB-177: a copy already under a_key is
        // never let go here: a private one goes to the release queue (freed on its rules, from a_now), one that shares
        // something is kept for the session, as every shared copy is.
        void Put(const std::string& a_key, const std::string& a_module, Copy a_copy, bool a_private, std::int64_t a_now = 0)
        {
            if (const auto it = _items.find(a_key); it != _items.end()) {
                if (it->second.privateCopy) {
                    _queue.push_back(Queued{ std::move(it->second.copy), a_key, a_now });
                } else {
                    _kept.push_back(std::move(it->second.copy));
                }
            }
            _items[a_key] = Item{ std::move(a_copy), a_module, ++_clock, a_private };
        }

        // Beyond kKeptPerModule looks, the module's least recently used private copies that nothing uses go to the
        // release queue. a_inUse(key): a handle or the 3D surface still uses that look. Returns how many went.
        std::size_t Trim(const std::string& a_module, const std::function<bool(const std::string&)>& a_inUse, std::int64_t a_now)
        {
            std::vector<std::pair<std::uint64_t, std::string>> mine;
            for (const auto& [key, item] : _items) {
                if (item.module == a_module) mine.emplace_back(item.use, key);
            }
            if (mine.size() <= kKeptPerModule) return 0;
            std::sort(mine.begin(), mine.end());  // oldest first
            std::size_t over = mine.size() - kKeptPerModule, moved = 0;
            for (const auto& [use, key] : mine) {
                if (moved == over) break;
                const auto it = _items.find(key);
                if (!it->second.privateCopy || a_inUse(key)) continue;
                _queue.push_back(Queued{ std::move(it->second.copy), key, a_now });
                _items.erase(it);
                ++moved;
            }
            return moved;
        }

        // Lets go of queued copies that left the cache at least kReleaseDelayMs ago and that only the queue holds
        // (a_holders(copy) == 1). The rest wait. Returns the keys let go.
        std::vector<std::string> Drain(std::int64_t a_now, const std::function<std::uint32_t(const Copy&)>& a_holders)
        {
            std::vector<std::string> gone;
            for (auto it = _queue.begin(); it != _queue.end();) {
                if (a_now - it->since >= kReleaseDelayMs && a_holders(it->copy) == 1) {
                    gone.push_back(it->key);
                    it = _queue.erase(it);  // the last reference goes here
                    ++_released;
                } else {
                    ++it;
                }
            }
            return gone;
        }

        // A load or closing DovahHub: every module's private copies beyond what's in use may go.
        std::size_t TrimAll(const std::function<bool(const std::string&)>& a_inUse, std::int64_t a_now)
        {
            std::vector<std::string> modules;
            for (const auto& [key, item] : _items) {
                if (std::find(modules.begin(), modules.end(), item.module) == modules.end()) modules.push_back(item.module);
            }
            std::size_t moved = 0;
            for (const auto& module : modules) moved += Trim(module, a_inUse, a_now);
            return moved;
        }

        Stats Count(const std::string& a_module = {}) const
        {
            Stats out;
            for (const auto& [key, item] : _items) {
                if (!a_module.empty() && item.module != a_module) continue;
                ++out.held;
                if (!item.privateCopy) ++out.retained;
            }
            out.queued = _queue.size();
            out.released = _released;
            return out;
        }
        bool Waiting() const { return !_queue.empty(); }

    private:
        struct Item
        {
            Copy copy;
            std::string module;
            std::uint64_t use = 0;
            bool privateCopy = false;
        };
        struct Queued
        {
            Copy copy;
            std::string key;
            std::int64_t since = 0;
        };
        std::map<std::string, Item> _items;
        std::vector<Queued> _queue;
        std::vector<Copy> _kept;  // DHUB-177: shared copies replaced under their key: never freed
        std::uint64_t _clock = 0;
        std::size_t _released = 0;
    };
}
