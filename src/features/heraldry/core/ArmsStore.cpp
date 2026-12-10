#include "core/ArmsStore.h"

#include <cstdio>
#include <cstdlib>

#include "core/heraldry/Blazon.h"
#include "core/heraldry/ShareCode.h"

namespace dovah
{
    namespace
    {
        constexpr std::uint32_t kMaxString = 1u << 20;  // 1 MiB per field: far above any shield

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


    std::optional<heraldry::Arms> ArmsStore::Get(std::string_view a_actor) const
    {
        std::scoped_lock lock(_lock);
        const auto       it = _arms.find(a_actor);
        if (it == _arms.end()) return std::nullopt;
        return it->second;
    }

    void ArmsStore::Set(std::string_view a_actor, const heraldry::Arms& a_arms)
    {
        std::scoped_lock lock(_lock);
        _arms.insert_or_assign(std::string(a_actor), a_arms);
    }

    bool ArmsStore::Erase(std::string_view a_actor)
    {
        std::scoped_lock lock(_lock);
        const auto       it = _arms.find(a_actor);
        if (it == _arms.end()) return false;
        _arms.erase(it);
        std::erase(_provisional, std::string(a_actor));
        return true;
    }

    void ArmsStore::Clear()
    {
        std::scoped_lock lock(_lock);
        _arms.clear();
        _provisional.clear();
        _differences.clear();
        _livery = heraldry::Difference::None;  // DHR-100
    }

    heraldry::Difference ArmsStore::Livery() const
    {
        std::scoped_lock lock(_lock);
        return _livery;
    }

    void ArmsStore::SetLivery(heraldry::Difference a_livery)
    {
        std::scoped_lock lock(_lock);
        _livery = a_livery < heraldry::Difference::kCount ? a_livery : heraldry::Difference::None;
    }

    std::vector<std::uint8_t> ArmsStore::WriteLivery() const { return { static_cast<std::uint8_t>(Livery()) }; }

    bool ArmsStore::ReadLivery(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version != kLiveryVersion || a_bytes.size() != 1 || a_bytes[0] >= static_cast<std::uint8_t>(heraldry::Difference::kCount)) return false;
        SetLivery(static_cast<heraldry::Difference>(a_bytes[0]));
        return true;
    }

    heraldry::Difference ArmsStore::DifferenceOf(std::string_view a_actor) const
    {
        std::scoped_lock lock(_lock);
        const auto       it = _differences.find(a_actor);
        return it == _differences.end() ? heraldry::Difference::None : it->second;
    }

    void ArmsStore::SetDifference(std::string_view a_actor, heraldry::Difference a_difference)
    {
        std::scoped_lock lock(_lock);
        if (const auto it = _differences.find(a_actor); it != _differences.end()) _differences.erase(it);
        if (a_difference != heraldry::Difference::None) _differences.emplace(std::string(a_actor), a_difference);
    }

    std::vector<std::string> ArmsStore::Differenced() const
    {
        std::scoped_lock         lock(_lock);
        std::vector<std::string> out;
        for (const auto& [key, _] : _differences) out.push_back(key);
        return out;
    }

    std::vector<std::uint8_t> ArmsStore::WriteDifferences() const
    {
        std::map<std::string, heraldry::Difference, std::less<>> copy;
        {
            std::scoped_lock lock(_lock);
            copy = _differences;
        }
        std::vector<std::uint8_t> out;
        PutU32(out, static_cast<std::uint32_t>(copy.size()));
        for (const auto& [key, difference] : copy) {
            PutString(out, key);
            out.push_back(static_cast<std::uint8_t>(difference));
        }
        return out;
    }

    bool ArmsStore::ReadDifferences(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version != kDifferenceVersion) return false;
        Reader     r{ a_bytes };
        const auto count = r.U32();
        if (!r.ok || count > 4096) return false;
        std::map<std::string, heraldry::Difference, std::less<>> loaded;
        for (std::uint32_t i = 0; i < count && r.ok; ++i) {
            auto key = r.String();
            if (!r.ok || r.at >= a_bytes.size()) return false;
            const auto d = a_bytes[r.at++];
            if (d == 0 || d >= static_cast<std::uint8_t>(heraldry::Difference::kCount)) return false;
            loaded.emplace(std::move(key), static_cast<heraldry::Difference>(d));
        }
        if (!r.ok || r.at != a_bytes.size()) return false;
        std::scoped_lock lock(_lock);
        _differences = std::move(loaded);
        return true;
    }

    bool ArmsStore::Provisional(std::string_view a_actor) const
    {
        std::scoped_lock lock(_lock);
        return std::ranges::find(_provisional, a_actor) != _provisional.end();
    }

    void ArmsStore::SetProvisional(std::string_view a_actor, bool a_provisional)
    {
        std::scoped_lock lock(_lock);
        std::erase(_provisional, std::string(a_actor));
        if (a_provisional) _provisional.emplace_back(a_actor);
    }

    std::vector<std::uint8_t> ArmsStore::WriteProvisional() const
    {
        std::vector<std::string> copy;
        {
            std::scoped_lock lock(_lock);
            copy = _provisional;
        }
        std::vector<std::uint8_t> out;
        PutU32(out, static_cast<std::uint32_t>(copy.size()));
        for (const auto& key : copy) PutString(out, key);
        return out;
    }

    bool ArmsStore::ReadProvisional(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version != kProvisionalVersion) return false;
        Reader     r{ a_bytes };
        const auto count = r.U32();
        if (!r.ok || count > 4096) return false;
        std::vector<std::string> keys;
        for (std::uint32_t i = 0; i < count && r.ok; ++i) keys.push_back(r.String());
        if (!r.ok || r.at != a_bytes.size()) return false;
        std::scoped_lock lock(_lock);
        _provisional = std::move(keys);
        return true;
    }

    std::size_t ArmsStore::Size() const
    {
        std::scoped_lock lock(_lock);
        return _arms.size();
    }

    std::vector<std::string> ArmsStore::Actors() const
    {
        std::scoped_lock         lock(_lock);
        std::vector<std::string> out;
        for (const auto& [key, _] : _arms) out.push_back(key);
        return out;
    }

    std::vector<std::uint8_t> ArmsStore::Write() const
    {
        std::map<std::string, heraldry::Arms, std::less<>> copy;
        {
            std::scoped_lock lock(_lock);
            copy = _arms;
        }
        std::vector<std::uint8_t> out;
        PutU32(out, static_cast<std::uint32_t>(copy.size()));
        for (const auto& [key, arms] : copy) {
            PutString(out, key);
            PutString(out, heraldry::ToJson(arms).Dump());
        }
        return out;
    }

    bool ArmsStore::Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version, std::size_t* a_skipped)
    {
        if (a_skipped) *a_skipped = 0;
        if (a_version != kFormatVersion) {
            Clear();
            return a_version < kFormatVersion;  // an older format holds nothing this version can use; a newer one is refused
        }
        Reader                                             r{ a_bytes };
        std::map<std::string, heraldry::Arms, std::less<>> loaded;
        const auto                                         count = r.U32();
        if (!r.ok || count > 4096) {
            Clear();
            return false;
        }
        for (std::uint32_t i = 0; i < count && r.ok; ++i) {
            auto       key = r.String();
            const auto text = r.String();
            if (!r.ok) break;
            if (auto arms = heraldry::FromJson(text)) loaded.insert_or_assign(std::move(key), std::move(*arms));
            else if (a_skipped) ++*a_skipped;
        }
        if (!r.ok || r.at != a_bytes.size()) {
            Clear();
            return false;
        }
        std::scoped_lock lock(_lock);
        _arms = std::move(loaded);
        return true;
    }

    std::string JsonEscape(std::string_view a_text)
    {
        std::string out;
        out.reserve(a_text.size() + 8);
        for (const char c : a_text) {
            switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(static_cast<unsigned char>(c)));
                    out += buf;
                } else {
                    out += c;
                }
            }
        }
        return out;
    }


    std::string ArmsJson(const heraldry::Arms& a_arms)
    {
        auto json = heraldry::ToJson(a_arms);
        json.Set("kind", json::Value::Str("arms"));
        json.Set("blazon", json::Value::Str(heraldry::Blazon(a_arms)));
        json.Set("code", json::Value::Str(heraldry::Encode(a_arms)));
        return json.Dump();
    }

    std::optional<std::string> JsonString(std::string_view a_json, std::string_view a_key)
    {
        // walk the object at depth 1 so a key inside a nested value or a string never matches
        int         depth = 0;
        std::size_t i = 0;
        auto readString = [&](std::string* a_out) -> bool {
            // a_json[i] is the opening quote
            ++i;
            while (i < a_json.size()) {
                const char c = a_json[i++];
                if (c == '"') return true;
                if (c != '\\') {
                    if (a_out) *a_out += c;
                    continue;
                }
                if (i >= a_json.size()) return false;
                const char e = a_json[i++];
                char       out = e;
                switch (e) {
                case 'n': out = '\n'; break;
                case 'r': out = '\r'; break;
                case 't': out = '\t'; break;
                case 'b': out = '\b'; break;
                case 'f': out = '\f'; break;
                case 'u': {
                    if (i + 4 > a_json.size()) return false;
                    const auto cp = static_cast<unsigned>(std::strtoul(std::string(a_json.substr(i, 4)).c_str(), nullptr, 16));
                    i += 4;
                    if (a_out) {
                        // BMP only; the page sends UTF-8 as is and escapes only control characters
                        if (cp < 0x80) *a_out += static_cast<char>(cp);
                        else if (cp < 0x800) { *a_out += static_cast<char>(0xC0 | (cp >> 6)); *a_out += static_cast<char>(0x80 | (cp & 0x3F)); }
                        else { *a_out += static_cast<char>(0xE0 | (cp >> 12)); *a_out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F)); *a_out += static_cast<char>(0x80 | (cp & 0x3F)); }
                    }
                    continue;
                }
                default: break;
                }
                if (a_out) *a_out += out;
            }
            return false;
        };
        bool expectKey = false;
        while (i < a_json.size()) {
            const char c = a_json[i];
            if (c == '{' || c == '[') { ++depth; expectKey = depth == 1 && c == '{'; ++i; continue; }
            if (c == '}' || c == ']') { --depth; ++i; continue; }
            if (c == ',') { expectKey = depth == 1; ++i; continue; }
            if (c == '"') {
                if (depth == 1 && expectKey) {
                    std::string key;
                    if (!readString(&key)) return std::nullopt;
                    expectKey = false;
                    while (i < a_json.size() && (a_json[i] == ' ' || a_json[i] == ':' || a_json[i] == '\t' || a_json[i] == '\r' || a_json[i] == '\n')) ++i;
                    if (key == a_key) {
                        if (i >= a_json.size() || a_json[i] != '"') return std::nullopt;
                        std::string value;
                        if (!readString(&value)) return std::nullopt;
                        return value;
                    }
                    continue;
                }
                if (!readString(nullptr)) return std::nullopt;
                continue;
            }
            ++i;
        }
        return std::nullopt;
    }
}
