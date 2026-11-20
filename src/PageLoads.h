#pragma once

// DHUB-139: Magelight releases hidden views when the game runs short of video memory, and loads each page again when
// it's shown, or once memory has been back a while. A page loaded again has lost everything DovahHub sent it, so
// DovahHub counts each view's page loads: a load after the first gets the first-load calls again and, when DovahHub is
// open, the open again. PrismaUI pages go through the same count. Pure, so the native tests hold it.

#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <unordered_map>

namespace DovahHub::PageLoads
{
    class Counter
    {
    public:
        // A page reached DOM ready. True when this view's page has loaded before: a load again.
        bool Loaded(std::uint64_t a_view)
        {
            const bool again = ++loads_[a_view] > 1;
            if (again) {
                ++reloads_;
            }
            return again;
        }

        std::uint32_t Loads(std::uint64_t a_view) const
        {
            const auto it = loads_.find(a_view);
            return it == loads_.end() ? 0 : it->second;
        }

        // Loads again this session, all views.
        std::uint32_t Reloads() const { return reloads_; }

        // The view is gone; a new view with the same handle starts from its first load.
        void Forget(std::uint64_t a_view) { loads_.erase(a_view); }

    private:
        std::unordered_map<std::uint64_t, std::uint32_t> loads_;
        std::uint32_t reloads_ = 0;
    };

    // The DovahHub.log line for a page loaded again: which view, how many this session, and what it's sent.
    inline std::string AgainLine(std::uint64_t a_view, std::uint32_t a_reloads, bool a_open, std::string_view a_screen)
    {
        std::string line = std::format("DovahHub: the page for view {} loaded again ({} this session); ", a_view, a_reloads);
        if (!a_open) {
            line += "DovahHub is closed, so it gets the first-load calls and stays hidden";
        } else if (a_screen.empty()) {
            line += "DovahHub is open, so it gets the first-load calls and the open again";
        } else {
            line += std::format("DovahHub is open for the {} screen, so it gets the first-load calls and that open again", a_screen);
        }
        return line;
    }
}
