#include "core/BannerStore.h"

namespace dovah
{
    namespace
    {
        constexpr std::uint32_t kMaxString = 1u << 20;

        void PutU32(std::vector<std::uint8_t>& a_out, std::uint32_t a_value)
        {
            for (int i = 0; i < 4; ++i) a_out.push_back(static_cast<std::uint8_t>(a_value >> (8 * i)));
        }

        void PutString(std::vector<std::uint8_t>& a_out, std::string_view a_text)
        {
            PutU32(a_out, static_cast<std::uint32_t>(a_text.size()));
            a_out.insert(a_out.end(), a_text.begin(), a_text.end());
        }

        struct Reader
        {
            const std::vector<std::uint8_t>& bytes;
            std::size_t                      at = 0;
            bool                             ok = true;

            std::uint32_t U32()
            {
                if (at + 4 > bytes.size()) { ok = false; return 0; }
                std::uint32_t v = 0;
                for (int i = 0; i < 4; ++i) v |= static_cast<std::uint32_t>(bytes[at + i]) << (8 * i);
                at += 4;
                return v;
            }

            std::uint8_t U8()
            {
                if (at + 1 > bytes.size()) { ok = false; return 0; }
                return bytes[at++];
            }

            std::string String()
            {
                const auto n = U32();
                if (!ok || n > kMaxString || at + n > bytes.size()) { ok = false; return {}; }
                std::string s(reinterpret_cast<const char*>(bytes.data() + at), n);
                at += n;
                return s;
            }
        };
    }

    std::optional<heraldry::Banner> BannerStore::Get(std::string_view a_actor) const
    {
        std::scoped_lock lock(_lock);
        const auto       it = _entries.find(a_actor);
        if (it == _entries.end()) return std::nullopt;
        return it->second.banner;
    }

    void BannerStore::Set(std::string_view a_actor, const heraldry::Banner& a_banner)
    {
        std::scoped_lock lock(_lock);
        const auto       it = _entries.find(a_actor);
        if (it == _entries.end()) _entries.emplace(std::string(a_actor), Entry{ a_banner, false });
        else it->second.banner = a_banner;
    }

    bool BannerStore::Shown(std::string_view a_actor) const
    {
        std::scoped_lock lock(_lock);
        const auto       it = _entries.find(a_actor);
        return it != _entries.end() && it->second.shown;
    }

    void BannerStore::Show(std::string_view a_actor, bool a_banner)
    {
        std::scoped_lock lock(_lock);
        const auto       it = _entries.find(a_actor);
        if (it != _entries.end()) it->second.shown = a_banner;
    }

    void BannerStore::Clear()
    {
        std::scoped_lock lock(_lock);
        _entries.clear();
    }

    std::size_t BannerStore::Size() const
    {
        std::scoped_lock lock(_lock);
        return _entries.size();
    }

    std::vector<std::uint8_t> BannerStore::Write() const
    {
        std::map<std::string, Entry, std::less<>> copy;
        {
            std::scoped_lock lock(_lock);
            copy = _entries;
        }
        std::vector<std::uint8_t> out;
        PutU32(out, static_cast<std::uint32_t>(copy.size()));
        for (const auto& [key, entry] : copy) {
            PutString(out, key);
            out.push_back(entry.shown ? 1 : 0);
            PutString(out, heraldry::ToJson(entry.banner).Dump());
        }
        return out;
    }

    bool BannerStore::Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version, std::size_t* a_skipped)
    {
        if (a_skipped) *a_skipped = 0;
        Clear();
        if (a_version != kFormatVersion) return false;
        Reader                                      r{ a_bytes };
        std::map<std::string, Entry, std::less<>> loaded;
        const auto                                  count = r.U32();
        for (std::uint32_t i = 0; r.ok && i < count; ++i) {
            auto       key = r.String();
            const auto shown = r.U8();
            const auto text = r.String();
            if (!r.ok) break;
            const auto json = json::Parse(text);
            auto       banner = json ? heraldry::BannerFromJson(*json) : std::nullopt;
            if (!banner || key.empty()) {
                if (a_skipped) ++*a_skipped;
                continue;
            }
            loaded.insert_or_assign(std::move(key), Entry{ std::move(*banner), shown == 1 });
        }
        if (!r.ok || r.at != a_bytes.size()) return false;
        std::scoped_lock lock(_lock);
        _entries = std::move(loaded);
        return true;
    }

    std::string BannerJson(const heraldry::Banner& a_banner)
    {
        auto json = heraldry::ToJson(a_banner);
        json.Set("code", json::Value::Str(heraldry::EncodeBanner(a_banner)));
        return json.Dump();
    }
}
