#pragma once
// DHUB-225, DHUB-227: the rules of DovahHub's own person views (docs/OWN-PREVIEWS-DESIGN.md), with no game or D3D
// types, so tests/preview-views.cpp checks them: which frame formats a view can be copied from, the key colour a
// cleared rectangle holds, which views draw this frame within the budget, when a view's picture can have changed, and
// the numbers the log reports.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "PreviewIdle.h"  // DHUB-231

namespace DovahHub::PreviewViews
{
    inline constexpr std::size_t kMaxViews = 5;         // live views at once
    // The slots: 0 is the page's person surface; faces (the Companions list's rows) take 1 to 3 (DHUB-229); the
    // Wardrobe's "before" copy, frozen as they looked before a try-on, takes the last (DHUB-230).
    inline constexpr std::size_t kFirstFaceSlot = 1;
    inline constexpr std::size_t kFaceSlotEnd = 4;      // one past the last face
    inline constexpr std::size_t kBeforeSlot = 4;
    static_assert(kFirstFaceSlot > 0 && kFaceSlotEnd <= kBeforeSlot && kBeforeSlot < kMaxViews);
    inline constexpr bool IsFaceSlot(std::size_t a_slot) { return a_slot >= kFirstFaceSlot && a_slot < kFaceSlotEnd; }
    // The person surface and the before copy turn as one: both use the page's camera; a face is seen straight on.
    inline constexpr bool UsesPageCamera(std::size_t a_slot) { return a_slot == 0 || a_slot == kBeforeSlot; }
    inline constexpr int kMaxWaitFrames = 6;            // a view that waited this long draws whatever the budget says
    inline constexpr double kBudgetRunningMs = 4.0;     // CPU per frame for all views while the game runs
    inline constexpr double kBudgetPausedMs = 8.0;      // while a page holds the game paused
    inline constexpr int kSettleFrames = 60;            // after a start, every frame draws (textures arrive late)
    inline constexpr int kRefreshFrames = 120;          // a still picture is drawn again this often anyway
    inline constexpr double kStatsPeriodMs = 10000.0;   // a stats line this often while views draw
    inline constexpr std::uint32_t kMinSidePx = 16;
    inline constexpr std::uint32_t kMaxSidePx = 2048;

    // DXGI format numbers (dxgiformat.h), kept here so the rules need no Windows header.
    enum : std::uint32_t
    {
        kR10G10B10A2Typeless = 23,
        kR10G10B10A2Unorm = 24,
        kR8G8B8A8Typeless = 27,
        kR8G8B8A8Unorm = 28,
        kR8G8B8A8UnormSrgb = 29,
        kB8G8R8A8Unorm = 87,
        kB8G8R8A8Typeless = 90,
        kB8G8R8A8UnormSrgb = 91,
    };

    enum class Pixels { Unsupported, Rgba8, Bgra8, Rgb10 };

    // The frame target a view is drawn in, as a scratch copy can read it: the copy is made typeless and read through a
    // UNORM view, so the bytes come out as stored (sRGB-encoded where the target is), never decoded.
    struct FrameFormat
    {
        Pixels pixels = Pixels::Unsupported;
        std::uint32_t typeless = 0;
        std::uint32_t read = 0;
        bool srgbTarget = false;
    };

    inline FrameFormat ClassifyFrame(std::uint32_t a_format, std::uint32_t a_samples)
    {
        if (a_samples != 1) return {};
        switch (a_format) {
        case kR8G8B8A8Unorm: return { Pixels::Rgba8, kR8G8B8A8Typeless, kR8G8B8A8Unorm, false };
        case kR8G8B8A8UnormSrgb: return { Pixels::Rgba8, kR8G8B8A8Typeless, kR8G8B8A8Unorm, true };
        case kB8G8R8A8Unorm: return { Pixels::Bgra8, kB8G8R8A8Typeless, kB8G8R8A8Unorm, false };
        case kB8G8R8A8UnormSrgb: return { Pixels::Bgra8, kB8G8R8A8Typeless, kB8G8R8A8Unorm, true };
        case kR10G10B10A2Unorm: return { Pixels::Rgb10, kR10G10B10A2Typeless, kR10G10B10A2Unorm, false };
        default: return {};
        }
    }

    inline const char* PixelsName(Pixels a_pixels)
    {
        switch (a_pixels) {
        case Pixels::Rgba8: return "RGBA8";
        case Pixels::Bgra8: return "BGRA8";
        case Pixels::Rgb10: return "RGB10A2";
        default: return "unsupported";
        }
    }

    // A cleared channel as the target stores it: ClearView on an sRGB target encodes the (linear) colour.
    inline float StoredChannel(float a_value, bool a_srgbTarget)
    {
        const float v = std::clamp(a_value, 0.0f, 1.0f);
        if (!a_srgbTarget) return v;
        return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
    }

    // How close a read pixel must be to the key to count as untouched backdrop: half a step of the coarsest channel
    // (8 bits), so rounding never splits the backdrop.
    inline constexpr float kKeyTolerance = 0.5f / 255.0f + 0.0005f;

    inline bool IsKey(const float a_rgb[3], const float a_key[3])
    {
        for (int i = 0; i < 3; ++i) {
            if (std::fabs(a_rgb[i] - a_key[i]) > kKeyTolerance) return false;
        }
        return true;
    }

    // A view's size in device pixels from its box in page pixels, the frame's size and the page's.
    struct SidePx
    {
        std::uint32_t w = 0, h = 0;
        bool valid = false;
    };

    inline SidePx ViewSize(double a_boxW, double a_boxH, double a_viewW, double a_viewH, std::uint32_t a_frameW, std::uint32_t a_frameH)
    {
        SidePx out;
        if (!(a_boxW > 0.0) || !(a_boxH > 0.0) || !(a_viewW > 0.0) || !(a_viewH > 0.0) || !a_frameW || !a_frameH) return out;
        const double w = std::ceil(a_boxW * a_frameW / a_viewW);
        const double h = std::ceil(a_boxH * a_frameH / a_viewH);
        if (!std::isfinite(w) || !std::isfinite(h)) return out;
        const double limitW = (std::min)(static_cast<double>(a_frameW), static_cast<double>(kMaxSidePx));
        const double limitH = (std::min)(static_cast<double>(a_frameH), static_cast<double>(kMaxSidePx));
        out.w = static_cast<std::uint32_t>(std::clamp(w, 0.0, limitW));
        out.h = static_cast<std::uint32_t>(std::clamp(h, 0.0, limitH));
        out.valid = out.w >= kMinSidePx && out.h >= kMinSidePx;
        return out;
    }

    // 64-bit FNV-1a over raw bytes: what a view's picture depends on, so an unchanged one skips its frame.
    inline constexpr std::uint64_t kSignatureSeed = 1469598103934665603ull;
    inline std::uint64_t Mix(std::uint64_t a_hash, const void* a_data, std::size_t a_size)
    {
        const auto* bytes = static_cast<const unsigned char*>(a_data);
        for (std::size_t i = 0; i < a_size; ++i) {
            a_hash = (a_hash ^ bytes[i]) * 1099511628211ull;
        }
        return a_hash;
    }
    template <class T>
    std::uint64_t MixValue(std::uint64_t a_hash, const T& a_value)
    {
        return Mix(a_hash, &a_value, sizeof(T));
    }

    // Whether a view needs a new picture this frame.
    struct DrawNeed
    {
        bool open = false;           // the view is open and its box is valid
        bool ready = false;          // the person is placed and measured
        bool forced = false;         // a portrait waits on it, or the copy was rebuilt
        int framesSinceStart = 0;
        int framesSinceDraw = 0;
        std::uint64_t signature = 0;
        std::uint64_t lastSignature = 0;
        bool drawnOnce = false;
    };

    inline bool NeedsDraw(const DrawNeed& a_need)
    {
        if (!a_need.open) return false;
        if (a_need.forced || !a_need.drawnOnce || !a_need.ready) return true;
        if (a_need.framesSinceStart < kSettleFrames) return true;
        if (a_need.signature != a_need.lastSignature) return true;
        return a_need.framesSinceDraw >= kRefreshFrames;
    }

    // The frame's turns: the newest view first, then the longest-waited, while the frame's CPU stays under the budget;
    // a view that has waited kMaxWaitFrames draws regardless.
    struct Turn
    {
        std::size_t slot = 0;
        bool wants = false;
        bool newest = false;
        int waited = 0;
        double lastCostMs = 0.0;
    };

    inline std::vector<std::size_t> PlanTurns(std::vector<Turn> a_turns, double a_budgetMs)
    {
        std::vector<std::size_t> order;
        std::erase_if(a_turns, [](const Turn& t) { return !t.wants; });
        std::stable_sort(a_turns.begin(), a_turns.end(), [](const Turn& a, const Turn& b) {
            if (a.newest != b.newest) return a.newest;
            return a.waited > b.waited;
        });
        double spent = 0.0;
        for (const auto& turn : a_turns) {
            const bool overdue = turn.waited >= kMaxWaitFrames;
            if (order.empty() || overdue || spent + turn.lastCostMs <= a_budgetMs) {
                order.push_back(turn.slot);
                spent += turn.lastCostMs;
            }
        }
        return order;
    }

    inline double ClampBudgetMs(double a_ms)
    {
        if (!std::isfinite(a_ms) || a_ms <= 0.0) return 0.0;  // 0: the default for the game's state
        return std::clamp(a_ms, 0.5, 20.0);
    }

    // DHUB-230: the Wardrobe's "before". Try on (or, in Your outfits, Equip) keeps the copy the person surface showed of
    // them (how they looked) before the outfit goes on; once the outfit's own copy is on the surface, the page is offered
    // the before, lays out its box, and the before slot shows the kept copy there. It lives only while they try an outfit
    // on (for the player: until the page leaves them), and only with the same person on the surface.
    struct BeforeState
    {
        std::uint32_t frozen = 0;        // whose copy is kept (0: none)
        bool trying = false;             // they still try an outfit on (not saved, taken off or left)
        std::uint32_t surface = 0;       // who the person surface shows (0: no one, as while it loads again)
        bool surfaceHoldsCopy = false;   // the surface shows the kept copy itself (the outfit's hasn't come, or is the same)
        bool offered = false;            // the page was told a before picture can show
        bool asked = false;              // the page has a box on screen for it
        bool shown = false;              // the before slot shows the copy now
        bool refused = false;            // it couldn't be shown this try-on (no GPU images, no game 3D)
    };
    enum class BeforeStep { Nothing, Offer, Withdraw, Begin, LetGo };
    struct BeforeAction
    {
        BeforeStep step = BeforeStep::Nothing;
        const char* why = "";
    };

    inline BeforeAction NextBeforeStep(const BeforeState& a_state)
    {
        if (a_state.frozen == 0) return {};
        if (!a_state.trying) return { BeforeStep::LetGo, "the try-on ended" };
        if (a_state.surface != 0 && a_state.surface != a_state.frozen) return { BeforeStep::LetGo, "another person is in the preview" };
        if (a_state.refused || a_state.surface == 0) return {};
        // One copy, one parent: while the surface shows the kept copy (the outfit's hasn't come, or looks the same), the
        // page has no before picture.
        if (a_state.surfaceHoldsCopy) return a_state.offered ? BeforeAction{ BeforeStep::Withdraw, "the preview shows that look" } : BeforeAction{};
        if (!a_state.offered) return { BeforeStep::Offer, "" };
        if (a_state.shown || !a_state.asked) return {};
        return { BeforeStep::Begin, "" };
    }

    // Per view, over one stats period.
    struct Stats
    {
        std::uint32_t drawn = 0;
        std::uint32_t skipped = 0;
        std::uint32_t waited = 0;
        double cpuMs = 0.0;
        double worstMs = 0.0;

        void Drew(double a_ms)
        {
            ++drawn;
            cpuMs += a_ms;
            worstMs = (std::max)(worstMs, a_ms);
        }
        double AverageMs() const { return drawn ? cpuMs / drawn : 0.0; }
        bool Any() const { return drawn || skipped || waited; }
    };

    inline std::string Describe(const Stats& a_stats, double a_periodMs)
    {
        const double seconds = a_periodMs > 0.0 ? a_periodMs / 1000.0 : 1.0;
        char text[160];
        std::snprintf(text, sizeof(text), "%.1f drawn/s, %.1f skipped/s, %.1f waited/s, %.2f ms a draw (worst %.2f)",
                      a_stats.drawn / seconds, a_stats.skipped / seconds, a_stats.waited / seconds, a_stats.AverageMs(), a_stats.worstMs);
        return text;
    }
}
