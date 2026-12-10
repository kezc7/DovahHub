#pragma once

#include "CombatCapture.h"
#include "core/Animation.h"
#include "core/Formatting.h"
#include "core/Overlay.h"
#include "core/TripleBuffer.h"

namespace dovah
{
    // DDA-47: Preview numbers on the tab's Settings page. Any thread: the next prepared frame puts a sample burst at the
    // screen's centre, with no actor and nothing counted.
    void RequestPreview() noexcept;

    // The overlay in two halves that share only a TripleBuffer of Snapshots:
    //  - Prepare, on the game thread, once a frame through the pump: queued hits become numbers, numbers are
    //    placed from the actors and the camera, the hit marker is worked out, and the result is published
    //    as a Snapshot. It never touches the movie.
    //  - Render, in the overlay menu's AdvanceMovie, on whatever thread the game runs it (OverlayRender.cpp):
    //    the movie is made to show the latest finished Snapshot. It touches no game object, takes no lock and
    //    waits for nothing; tools/check_threads.py fails the build if it does.
    class Renderer
    {
    public:
        static Renderer& GetSingleton() noexcept;

        // kDataLoaded: Prepare runs from the next frame on, every frame, through the pump
        void Start() noexcept;
        // game thread only
        void Prepare() noexcept;
        // the overlay's own update, any thread
        void Render(RE::GFxMovieView* movie) noexcept;

        // Any thread: the next prepared frame clears every number and the hit marker before anything else.
        void RequestClear() noexcept { _clearRequested.store(true, std::memory_order_release); }
        // DamageMenu loaded a new movie (DDA-31): the next draw starts from nothing, as the movie does
        void MovieLoaded() noexcept { _movies.fetch_add(1, std::memory_order_release); }
        [[nodiscard]] bool IsEnabled() const noexcept { return _enabled; }
        // DHUB-213: DovahHub.ini [Features] DamageNumbers, at the start. Off: each frame still moves the hits into the
        // stats and the fight record, and nothing is worked out for an overlay that isn't there.
        void SetNumbers(bool shown) noexcept { _enabled = shown; }
        // frames prepared so far (the self-test reads it)
        [[nodiscard]] std::uint64_t Prepared() const noexcept { return _snapshots.Published(); }

    private:
        struct ActiveNumber
        {
            core::PresentationEvent event{};
            core::TimePoint created{};
            // where the target was when it appeared, for bFollowActors = false
            RE::NiPoint3 anchor{};
            std::uint32_t serial{};
            std::uint32_t target{};
            std::string text;
            std::string label;
            std::string labelFont;
            std::uint32_t colour{};
            bool active{ false };
            bool placementLogged{ false };
            // DDA-42: how far it's moved up, in movie pixels, to keep clear of another target's numbers
            float lift{};
            // DDA-47: a preview number, fixed on the screen at (screenX, screenY) of the frame, with no actor
            bool screen{ false };
            float screenX{};
            float screenY{};
        };

        Renderer() = default;
        void Clear() noexcept;
        void Publish(bool keepNumbers) noexcept;
        void Separate(bool on) noexcept;
        void AddPreview(const core::Config& config, core::TimePoint now);
        void UpdateReadout(const core::Config& config, core::TimePoint now);

        // ---- the game thread's ----
        std::array<ActiveNumber, core::overlay::kSlots> _active{};
        core::overlay::Marker _marker{};
        std::uint32_t _nextSerial{ 0 };
        std::uint64_t _frame{ 0 };
        bool _suspended{ false };
        bool _disabled{ false };
        bool _started{ false };
        bool _enabled{ true };
        std::atomic<bool> _clearRequested{ false };
        // DDA-45: the readout's last figures, kept to fade out with once the fight ends
        bool _readoutShown{ false };
        double _readoutDps{};
        double _readoutDealt{};
        float _readoutSeconds{};
        core::TimePoint _readoutEnded{};
        // DDA-47: the preview's hit marker
        core::TimePoint _previewMarkerUntil{};

        // ---- shared ----
        core::TripleBuffer<core::overlay::Snapshot> _snapshots;
        // movies DamageMenu has loaded; a change means the one being drawn is new and shows nothing yet
        std::atomic<std::uint32_t> _movies{ 0 };
        // DDA-42: the movie's visible frame in movie pixels, as the overlay last drew it, for keeping numbers apart
        std::atomic<float> _frameWidth{ 1280.0F };
        std::atomic<float> _frameHeight{ 720.0F };

        // ---- the overlay update's ----
        core::overlay::Drawn _drawn{};
        // the _movies count _drawn belongs to
        std::uint32_t _drawnMovies{ 0 };
        core::overlay::Actions _actions{};
        // a second update arriving while one draws skips its frame rather than waiting
        std::atomic_flag _rendering{};
    };
}
