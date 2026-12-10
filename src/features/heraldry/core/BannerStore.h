#pragma once

#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/heraldry/Banner.h"

namespace dovah
{
    // Per-save store for banners (DHR-27), beside ArmsStore: each actor's banner, and whether the banner is the design
    // shown instead of the heraldic arms. Its own co-save record, so saves from before banners load unchanged.
    class BannerStore
    {
    public:
        static constexpr std::uint32_t kFormatVersion = 1;

        std::optional<heraldry::Banner> Get(std::string_view a_actor) const;
        void                            Set(std::string_view a_actor, const heraldry::Banner& a_banner);
        // the banner is shown (only when the actor has one)
        bool                            Shown(std::string_view a_actor) const;
        void                            Show(std::string_view a_actor, bool a_banner);
        void                            Clear();
        std::size_t                     Size() const;

        // co-save record body: count, then each actor key, a shown byte and the banner as JSON. Read returns false (and
        // leaves the store empty) on a damaged or newer record; banners that no longer validate are skipped.
        std::vector<std::uint8_t> Write() const;
        bool                      Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version, std::size_t* a_skipped = nullptr);

    private:
        struct Entry
        {
            heraldry::Banner banner;
            bool             shown = false;
        };
        mutable std::mutex                          _lock;
        std::map<std::string, Entry, std::less<>> _entries;
    };

    // GetArmsJson's reply for a banner: the banner JSON with "code" added ("kind" is "banner")
    std::string BannerJson(const heraldry::Banner& a_banner);
}
