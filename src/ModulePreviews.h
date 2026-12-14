#pragma once
// DHUB-51: the module creature previews behind DovahHub_API.h's RequestPreview to ReleasePreview. What a module
// asks for (a loaded actor, or a copy built from its records), the handles, each module's limits and the
// capture tickets. No game types here, so the native tests can use it; main.cpp builds and shows the copies.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "third_party/nlohmann/json.hpp"

namespace DovahHub::ModulePreviews
{
    // Live-3D copies a module may ask for in a session (distinct actors). Each is kept for the session, as
    // every preview copy is, so the limit bounds the memory a module can hold.
    inline constexpr int kLiveActorsPerModule = 2;
    // Until 0.98.2: copies built from records a module could hold in a session (distinct looks). Since DHUB-77 there
    // is no such limit (unused copies are let go, PreviewLifetime.h); kept for the tests that count past it.
    inline constexpr int kFileCopiesPerModule = 48;
    inline constexpr std::size_t kMaxArmor = 8;
    inline constexpr std::size_t kMaxOverrides = 16;
    inline constexpr std::uint32_t kMinCaptureSide = 16;
    inline constexpr std::uint32_t kMaxCaptureSide = 2048;

    struct Override
    {
        std::string match;    // a shape's name, or the start of its diffuse texture's path
        std::string diffuse;  // textures\...\x.dds
        bool operator==(const Override&) const = default;
    };

    struct Spec
    {
        enum class Kind { Actor, Files };
        Kind kind = Kind::Actor;
        std::string actor;  // "Plugin.esm|0x1234" (Kind::Actor)
        std::string base;   // the actor base record (Kind::Files)
        std::string race;   // optional: the base's race when empty
        std::string skin;   // optional: the base's skin, then the race's
        int sex = 0;        // 0 male, 1 female
        std::vector<std::string> armor;
        std::vector<Override> overrides;  // Kind::Files only
        bool head = false;  // "frame": "head" starts the view closer in

        // One string per look: the same look finds the copy already made.
        std::string Key() const
        {
            std::string key = kind == Kind::Actor ? "actor:" + actor : "files:" + base + ";" + race + ";" + skin + ";" + std::to_string(sex);
            for (const auto& item : armor) key += ";a=" + item;
            for (const auto& item : overrides) key += ";o=" + item.match + ">" + item.diffuse;
            return key;
        }
    };

    inline std::string Lower(std::string_view a_text)
    {
        std::string out(a_text);
        std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    }

    // "Plugin.esp|0x1A2B" or "Plugin.esp|1A2B": the API's key form for a record.
    inline bool IsFormKey(std::string_view a_text)
    {
        const auto bar = a_text.find('|');
        if (a_text.size() > 300 || bar == std::string_view::npos || bar == 0 || a_text.find('|', bar + 1) != std::string_view::npos) {
            return false;
        }
        auto hex = a_text.substr(bar + 1);
        if (hex.size() > 2 && hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X')) hex.remove_prefix(2);
        if (hex.empty() || hex.size() > 8) return false;
        return std::all_of(hex.begin(), hex.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
    }

    // A texture path inside the game's Data: "textures\..." ending in .dds, no drive, no "..", backslashes.
    inline std::optional<std::string> TexturePath(std::string_view a_text)
    {
        std::string path(a_text);
        std::replace(path.begin(), path.end(), '/', '\\');
        const auto lower = Lower(path);
        if (path.size() < 14 || path.size() > 260 || !lower.starts_with("textures\\") || !lower.ends_with(".dds") ||
            lower.find("..") != std::string::npos || lower.find(':') != std::string::npos) {
            return std::nullopt;
        }
        return path;
    }

    // A match is a shape's name or the start of a diffuse path, compared without case and with either slash.
    inline bool OverrideMatches(std::string_view a_match, std::string_view a_shapeName, std::string_view a_diffuse)
    {
        auto norm = [](std::string_view s) {
            auto out = Lower(s);
            std::replace(out.begin(), out.end(), '/', '\\');
            if (out.starts_with("data\\")) out.erase(0, 5);
            if (out.starts_with("textures\\")) out.erase(0, 9);
            return out;
        };
        if (a_match.empty()) return false;
        if (Lower(a_match) == Lower(a_shapeName)) return true;
        const auto match = norm(a_match);
        return !match.empty() && norm(a_diffuse).starts_with(match);
    }

    // The module's JSON, checked; nullopt with why when it isn't a preview it can ask for.
    inline std::optional<Spec> ParseSpec(std::string_view a_json, std::string& a_why)
    {
        const auto root = nlohmann::json::parse(a_json.begin(), a_json.end(), nullptr, false);
        if (root.is_discarded() || !root.is_object()) {
            a_why = "not a JSON object";
            return std::nullopt;
        }
        const auto text = [&](const char* a_key) -> std::optional<std::string> {
            const auto it = root.find(a_key);
            if (it == root.end() || it->is_null()) return std::string{};
            if (!it->is_string()) return std::nullopt;
            return it->get<std::string>();
        };
        const auto key = [&](const char* a_key, bool a_required) -> std::optional<std::string> {
            const auto value = text(a_key);
            if (!value || (value->empty() && a_required) || (!value->empty() && !IsFormKey(*value))) {
                a_why = std::string("\"") + a_key + "\" must be a record key like \"Skyrim.esm|0x109E3\"";
                return std::nullopt;
            }
            return value;
        };
        Spec spec;
        const bool hasActor = root.contains("actor"), hasBase = root.contains("base");
        if (hasActor == hasBase) {
            a_why = "give either \"actor\" or \"base\"";
            return std::nullopt;
        }
        if (hasActor) {
            const auto actor = key("actor", true);
            if (!actor) return std::nullopt;
            spec.kind = Spec::Kind::Actor;
            spec.actor = *actor;
        } else {
            const auto base = key("base", true), race = base ? key("race", false) : std::nullopt, skin = race ? key("skin", false) : std::nullopt;
            if (!base || !race || !skin) return std::nullopt;
            spec.kind = Spec::Kind::Files;
            spec.base = *base, spec.race = *race, spec.skin = *skin;
            if (const auto it = root.find("sex"); it != root.end()) {
                if (!it->is_number_integer() || (it->get<int>() != 0 && it->get<int>() != 1)) {
                    a_why = "\"sex\" is 0 or 1";
                    return std::nullopt;
                }
                spec.sex = it->get<int>();
            }
            if (const auto it = root.find("armor"); it != root.end()) {
                if (!it->is_array() || it->size() > kMaxArmor) {
                    a_why = "\"armor\" is a list of at most 8 record keys";
                    return std::nullopt;
                }
                for (const auto& item : *it) {
                    if (!item.is_string() || !IsFormKey(item.get<std::string>())) {
                        a_why = "\"armor\" is a list of record keys";
                        return std::nullopt;
                    }
                    spec.armor.push_back(item.get<std::string>());
                }
            }
        }
        if (const auto it = root.find("overrides"); it != root.end()) {
            if (spec.kind != Spec::Kind::Files) {
                a_why = "\"overrides\" apply to copies built from records (\"base\"), not to a live actor";
                return std::nullopt;
            }
            if (!it->is_array() || it->size() > kMaxOverrides) {
                a_why = "\"overrides\" is a list of at most 16 {match, diffuse}";
                return std::nullopt;
            }
            for (const auto& item : *it) {
                const auto match = item.is_object() && item.contains("match") && item["match"].is_string() ? item["match"].get<std::string>() : std::string{};
                const auto diffuse = item.is_object() && item.contains("diffuse") && item["diffuse"].is_string()
                                         ? TexturePath(item["diffuse"].get<std::string>()) : std::nullopt;
                if (match.empty() || match.size() > 260 || !diffuse) {
                    a_why = "each override is {\"match\": a shape name or texture path start, \"diffuse\": \"textures\\\\...dds\"}";
                    return std::nullopt;
                }
                spec.overrides.push_back({ match, *diffuse });
            }
        }
        if (const auto frame = text("frame"); !frame || (!frame->empty() && *frame != "full" && *frame != "head")) {
            a_why = "\"frame\" is \"full\" or \"head\"";
            return std::nullopt;
        } else {
            spec.head = *frame == "head";
        }
        if (const auto pose = text("pose"); !pose || (!pose->empty() && *pose != "default")) {
            a_why = "\"pose\" is \"default\" (the only pose for now)";
            return std::nullopt;
        }
        return spec;
    }

    // An element id from a module: letters, digits, '-' and '_', at most 64.
    inline bool IsElementId(std::string_view a_id)
    {
        return !a_id.empty() && a_id.size() <= 64 &&
               std::all_of(a_id.begin(), a_id.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_'; });
    }

    struct Entry
    {
        std::uint32_t handle = 0;
        std::string module;
        Spec spec;
    };

    // The handles modules hold (game thread). Handles are dropped on every load and when DovahHub closes; the
    // limits count for the whole session, because the copies behind them are kept for the session.
    class Registry
    {
    public:
        enum class Added { Ok, LiveLimit, FileLimit };

        // a_liveActor: the actor is loaded and its live 3D will be copied. a_newFileLook: a copy built from
        // records that this module hasn't asked for before.
        Added Add(const std::string& a_module, const Spec& a_spec, bool a_liveActor, std::uint32_t& a_out)
        {
            a_out = 0;
            if (a_liveActor) {
                auto& actors = live[a_module];
                if (!actors.contains(a_spec.actor) && static_cast<int>(actors.size()) >= kLiveActorsPerModule) return Added::LiveLimit;
                actors.insert(a_spec.actor);
            }
            // From 0.98.2 (DHUB-77) looks built from records have no limit: unused ones are let go (PreviewLifetime.h).
            if (a_spec.kind == Spec::Kind::Files) files[a_module].insert(a_spec.Key());
            if (++next == 0) ++next;
            a_out = next;
            entries[a_out] = Entry{ a_out, a_module, a_spec };
            return Added::Ok;
        }
        const Entry* Find(std::uint32_t a_handle) const
        {
            const auto it = entries.find(a_handle);
            return it == entries.end() ? nullptr : &it->second;
        }
        bool Remove(std::uint32_t a_handle) { return entries.erase(a_handle) > 0; }
        // A handle of that module still names that look built from records.
        bool UsesLook(const std::string& a_module, const std::string& a_key) const
        {
            for (const auto& [handle, entry] : entries) {
                if (entry.module == a_module && entry.spec.kind == Spec::Kind::Files && entry.spec.Key() == a_key) return true;
            }
            return false;
        }
        std::size_t Clear()
        {
            const auto count = entries.size();
            entries.clear();
            return count;
        }
        std::size_t Count() const { return entries.size(); }
        int LiveActors(const std::string& a_module) const
        {
            const auto it = live.find(a_module);
            return it == live.end() ? 0 : static_cast<int>(it->second.size());
        }
        int FileLooks(const std::string& a_module) const
        {
            const auto it = files.find(a_module);
            return it == files.end() ? 0 : static_cast<int>(it->second.size());
        }

    private:
        std::uint32_t next = 0;
        std::map<std::uint32_t, Entry> entries;
        std::map<std::string, std::set<std::string>> live;
        std::map<std::string, std::set<std::string>> files;
    };

    enum class CaptureState : std::int32_t { Pending = 0, Saved = 1, Failed = 2, Unknown = 3 };

    // Capture tickets (any thread). A ticket names its file, so it is unique across sessions: the session's start
    // second in the high bits, a counter below. Entries are never removed, so GetCapturePath's pointer lasts.
    class Captures
    {
    public:
        explicit Captures(std::uint64_t a_sessionSeconds = 0) : seed((a_sessionSeconds & 0xFFFFFFFFFull) << 20) {}

        // DHUB-240: a_inPictures (DovahHub's own, or an API 1.1 module): "modules/<id>/<ticket>.png" in the pictures
        // folder, which is also the page's picture request path. Otherwise (API 1.0) "modules/<id>/captures/<ticket>.png"
        // in the page folder, as before.
        std::uint64_t Begin(const std::string& a_module, bool a_inPictures = false)
        {
            std::lock_guard lock(mutex);
            const auto ticket = seed | (++counter & 0xFFFFF);
            auto& item = items[ticket];
            item.state = CaptureState::Pending;
            item.inPictures = a_inPictures;
            item.path = "modules/" + a_module + (a_inPictures ? "/" : "/captures/") + std::to_string(ticket) + ".png";
            return ticket;
        }
        // DHUB-240: where the ticket's file is written: a_pictures / path, or a_page / path for an API 1.0 module. Empty
        // for an unknown ticket.
        std::filesystem::path FileOf(std::uint64_t a_ticket, const std::filesystem::path& a_page, const std::filesystem::path& a_pictures) const
        {
            std::lock_guard lock(mutex);
            const auto it = items.find(a_ticket);
            if (it == items.end()) return {};
            return (it->second.inPictures ? a_pictures : a_page) / std::filesystem::path(it->second.path);
        }
        bool InPictures(std::uint64_t a_ticket) const
        {
            std::lock_guard lock(mutex);
            const auto it = items.find(a_ticket);
            return it != items.end() && it->second.inPictures;
        }
        // a_reason: why it failed, for the log and the self-test ("" when saved).
        void Finish(std::uint64_t a_ticket, bool a_saved, std::string_view a_reason = {})
        {
            std::lock_guard lock(mutex);
            if (const auto it = items.find(a_ticket); it != items.end() && it->second.state == CaptureState::Pending) {
                it->second.state = a_saved ? CaptureState::Saved : CaptureState::Failed;
                if (!a_saved) it->second.reason = std::string(a_reason.substr(0, 200));
            }
        }
        std::string Reason(std::uint64_t a_ticket) const
        {
            std::lock_guard lock(mutex);
            const auto it = items.find(a_ticket);
            return it == items.end() ? std::string{} : it->second.reason;
        }
        CaptureState State(std::uint64_t a_ticket) const
        {
            std::lock_guard lock(mutex);
            const auto it = items.find(a_ticket);
            return it == items.end() ? CaptureState::Unknown : it->second.state;
        }
        // The file's path inside the pictures folder (API 1.1: the page's picture request path) or DovahHub's view folder
        // (API 1.0: also usable as an <img src> in the module's page).
        const char* Path(std::uint64_t a_ticket) const
        {
            std::lock_guard lock(mutex);
            const auto it = items.find(a_ticket);
            return it == items.end() || it->second.state != CaptureState::Saved ? "" : it->second.path.c_str();
        }
        std::string PathOf(std::uint64_t a_ticket) const
        {
            std::lock_guard lock(mutex);
            const auto it = items.find(a_ticket);
            return it == items.end() ? std::string{} : it->second.path;
        }

    private:
        struct Item
        {
            CaptureState state = CaptureState::Unknown;
            bool inPictures = false;  // DHUB-240
            std::string path;
            std::string reason;
        };
        mutable std::mutex mutex;
        std::uint64_t seed = 0;
        std::uint64_t counter = 0;
        std::map<std::uint64_t, Item> items;
    };

    struct Rect
    {
        std::uint32_t x = 0, y = 0, w = 0, h = 0;
        bool operator==(const Rect&) const = default;
    };

    // The centred part of a w x h picture with the aspect of a_outW x a_outH.
    inline Rect CropToAspect(std::uint32_t a_w, std::uint32_t a_h, std::uint32_t a_outW, std::uint32_t a_outH)
    {
        if (!a_w || !a_h || !a_outW || !a_outH) return {};
        Rect r{ 0, 0, a_w, a_h };
        // Wider than wanted: trim the sides; taller: trim top and bottom.
        if (static_cast<std::uint64_t>(a_w) * a_outH > static_cast<std::uint64_t>(a_h) * a_outW) {
            r.w = static_cast<std::uint32_t>((static_cast<std::uint64_t>(a_h) * a_outW + a_outH / 2) / a_outH);
            r.w = std::clamp<std::uint32_t>(r.w, 1, a_w);
            r.x = (a_w - r.w) / 2;
        } else {
            r.h = static_cast<std::uint32_t>((static_cast<std::uint64_t>(a_w) * a_outH + a_outW / 2) / a_outW);
            r.h = std::clamp<std::uint32_t>(r.h, 1, a_h);
            r.y = (a_h - r.h) / 2;
        }
        return r;
    }

    // RGBA a_w x a_h: the a_crop part, averaged down to a_outW x a_outH (never up: empty when it would be).
    inline std::vector<std::uint8_t> CropAndScale(const std::vector<std::uint8_t>& a_rgba, std::uint32_t a_w, std::uint32_t a_h,
                                                  Rect a_crop, std::uint32_t a_outW, std::uint32_t a_outH)
    {
        if (a_rgba.size() != static_cast<std::size_t>(a_w) * a_h * 4 || !a_crop.w || !a_crop.h || a_crop.x + a_crop.w > a_w ||
            a_crop.y + a_crop.h > a_h || !a_outW || !a_outH || a_outW > a_crop.w || a_outH > a_crop.h) {
            return {};
        }
        std::vector<std::uint8_t> out(static_cast<std::size_t>(a_outW) * a_outH * 4);
        for (std::uint32_t oy = 0; oy < a_outH; ++oy) {
            const std::uint32_t y0 = a_crop.y + static_cast<std::uint32_t>(static_cast<std::uint64_t>(oy) * a_crop.h / a_outH);
            const std::uint32_t y1 = (std::max)(y0 + 1, a_crop.y + static_cast<std::uint32_t>(static_cast<std::uint64_t>(oy + 1) * a_crop.h / a_outH));
            for (std::uint32_t ox = 0; ox < a_outW; ++ox) {
                const std::uint32_t x0 = a_crop.x + static_cast<std::uint32_t>(static_cast<std::uint64_t>(ox) * a_crop.w / a_outW);
                const std::uint32_t x1 = (std::max)(x0 + 1, a_crop.x + static_cast<std::uint32_t>(static_cast<std::uint64_t>(ox + 1) * a_crop.w / a_outW));
                std::uint64_t sum[4]{};
                for (std::uint32_t y = y0; y < y1; ++y) {
                    for (std::uint32_t x = x0; x < x1; ++x) {
                        const auto* p = a_rgba.data() + (static_cast<std::size_t>(y) * a_w + x) * 4;
                        for (int c = 0; c < 4; ++c) sum[c] += p[c];
                    }
                }
                const std::uint64_t n = static_cast<std::uint64_t>(y1 - y0) * (x1 - x0);
                auto* o = out.data() + (static_cast<std::size_t>(oy) * a_outW + ox) * 4;
                for (int c = 0; c < 4; ++c) o[c] = static_cast<std::uint8_t>((sum[c] + n / 2) / n);
            }
        }
        return out;
    }
}
