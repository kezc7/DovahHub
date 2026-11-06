#pragma once
// Interface text native builds from parts ("Made " + name + "."). Ui() takes the English template the
// catalogue holds (web/locales/en.json, "Made {0}.") and the parts, and returns the English words, so logs,
// the HUD and the English page read as before. It also keeps the template and parts for that text; they
// go to the page ahead of the next script it receives (TakeScript), so the page shows the text in its
// language from the catalogue instead of guessing the template from the words.
// No game types here, so the native tests can use it.
#include "third_party/nlohmann/json.hpp"
#include <cstddef>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace DovahHub::UiText
{
    struct Entry
    {
        std::string text, templ;
        std::vector<std::string> parts;
    };

    // Bounded: while no page is open nothing takes them, and the oldest go first.
    inline constexpr std::size_t kMaxPending = 512;
    inline std::mutex mutex;
    inline std::vector<Entry> pending;
    // The last texts built, kept after the page takes them: native text shown outside the page (HUD lines)
    // is translated from its template too (NativeText.h).
    inline constexpr std::size_t kMaxRecent = 256;
    inline std::deque<Entry> recent;
    // While set, on this thread only, Ui() keeps what it builds here instead of for the page: a story
    // export gathers how each line it tells was made.
    inline constexpr std::size_t kMaxCapture = 40000;
    inline thread_local std::vector<Entry>* capture = nullptr;
    struct Capture
    {
        explicit Capture(std::vector<Entry>& a_into) { capture = &a_into; }
        ~Capture() { capture = nullptr; }
        Capture(const Capture&) = delete;
        Capture& operator=(const Capture&) = delete;
    };

    inline std::string Part(std::string_view a_value) { return std::string(a_value); }
    inline std::string Part(const std::string& a_value) { return a_value; }
    inline std::string Part(const char* a_value) { return a_value ? std::string(a_value) : std::string(); }
    template <class T>
        requires std::is_integral_v<T>
    std::string Part(T a_value)
    {
        return std::to_string(a_value);
    }

    // {0}, {1}, ... replaced by the parts; anything else is kept.
    inline std::string Fill(std::string_view a_templ, const std::vector<std::string>& a_parts)
    {
        std::string out;
        out.reserve(a_templ.size() + 32);
        for (std::size_t i = 0; i < a_templ.size(); ++i) {
            if (a_templ[i] == '{') {
                std::size_t j = i + 1, n = 0;
                while (j < a_templ.size() && a_templ[j] >= '0' && a_templ[j] <= '9') n = n * 10 + (a_templ[j++] - '0');
                if (j > i + 1 && j < a_templ.size() && a_templ[j] == '}' && n < a_parts.size()) {
                    out += a_parts[n];
                    i = j;
                    continue;
                }
            }
            out += a_templ[i];
        }
        return out;
    }

    template <class... A>
    std::string Ui(std::string_view a_templ, const A&... a_parts)
    {
        std::vector<std::string> parts{ Part(a_parts)... };
        auto text = Fill(a_templ, parts);
        if (capture) {
            if (capture->size() < kMaxCapture) capture->push_back({ text, std::string(a_templ), std::move(parts) });
            return text;
        }
        const std::lock_guard lock{ mutex };
        if (recent.size() >= kMaxRecent) recent.pop_front();
        recent.push_back({ text, std::string(a_templ), parts });
        if (pending.size() >= kMaxPending) pending.erase(pending.begin());
        pending.push_back({ text, std::string(a_templ), std::move(parts) });
        return text;
    }

    // How a text was built, if it is one of the last ones built; the newest first.
    inline std::optional<Entry> Recent(std::string_view a_text)
    {
        const std::lock_guard lock{ mutex };
        for (auto it = recent.rbegin(); it != recent.rend(); ++it) {
            if (it->text == a_text) return *it;
        }
        return std::nullopt;
    }

    // The page call that teaches it the texts built since the last one; empty when there are none.
    inline std::string TakeScript()
    {
        std::vector<Entry> taken;
        {
            const std::lock_guard lock{ mutex };
            taken.swap(pending);
        }
        if (taken.empty()) return {};
        nlohmann::json list = nlohmann::json::array();
        for (const auto& e : taken) list.push_back({ { "s", e.text }, { "t", e.templ }, { "a", e.parts } });
        return "window.DovahHubI18n&&DovahHubI18n.learn(" + list.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) + ");";
    }
}

namespace DovahHub
{
    using UiText::Ui;
}
