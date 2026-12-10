#include "pch.h"
#include "Renderer.h"
#include "SelfTest.h"

// RENDER PATH: this whole file runs in the overlay menu's AdvanceMovie, on whatever thread the game runs
// it. It reads the latest finished Snapshot and calls the movie, and nothing else: no actor, form, camera,
// UI or player lookups, no lock, no wait, no log. tools/check_threads.py holds it to that.
namespace dovah
{
    void Renderer::Render(RE::GFxMovieView* movie) noexcept
    {
        if (!movie) return;
        // one update draws at a time; another arriving meanwhile skips its frame rather than waiting
        if (_rendering.test_and_set(std::memory_order_acquire)) return;
        // DDA-31: a movie loaded since the last draw has none of the numbers drawn before; forget them, so each is
        // created again rather than only moved
        if (const auto movies = _movies.load(std::memory_order_acquire); movies != _drawnMovies) {
            _drawn = {};
            _drawnMovies = movies;
        }
        const auto& snapshot = _snapshots.Latest();
        selftest::OnRender(movie);
        if (movie->GetVisible()) {
            core::overlay::Plan(snapshot, _drawn, _actions);
            const auto frame = movie->GetVisibleFrameRect();
            const double width = frame.right - frame.left;
            const double height = frame.bottom - frame.top;
            // DDA-42: the game thread sizes the numbers' boxes from it
            _frameWidth.store(static_cast<float>(width), std::memory_order_relaxed);
            _frameHeight.store(static_cast<float>(height), std::memory_order_relaxed);
            const double centreX = (frame.left + frame.right) * 0.5;
            const double centreY = (frame.top + frame.bottom) * 0.5;
            for (std::size_t i = 0; i < _actions.count; ++i) {
                const auto [step, slot] = _actions.list[i];
                const auto& number = snapshot.numbers[slot];
                const RE::GFxValue id(static_cast<std::int32_t>(slot));
                switch (step) {
                case core::overlay::Step::Remove:
                    movie->InvokeNoReturn("dovahDamage.removeNumber", &id, 1);
                    break;
                case core::overlay::Step::Create: {
                    const std::array<RE::GFxValue, 6> args{ id, RE::GFxValue(number.text.c_str()), RE::GFxValue(static_cast<double>(number.colour)),
                                                             RE::GFxValue(number.label.c_str()), RE::GFxValue(number.labelFont.c_str()),
                                                             RE::GFxValue(number.top) };
                    movie->InvokeNoReturn("dovahDamage.createNumber", args.data(), static_cast<std::uint32_t>(args.size()));
                    selftest::NoteDrawn(number.target, movie, slot, number.text);
                    break;
                }
                case core::overlay::Step::Place: {
                    const std::array<RE::GFxValue, 5> args{ id, RE::GFxValue(frame.left + width * number.x + number.dx),
                                                             RE::GFxValue(frame.top + height * number.y + number.dy),
                                                             RE::GFxValue(static_cast<double>(number.scale)),
                                                             RE::GFxValue(static_cast<double>(number.alpha)) };
                    movie->InvokeNoReturn("dovahDamage.updateNumber", args.data(), static_cast<std::uint32_t>(args.size()));
                    break;
                }
                case core::overlay::Step::Hide:
                    movie->InvokeNoReturn("dovahDamage.hideNumber", &id, 1);
                    break;
                case core::overlay::Step::ShowMarker:
                case core::overlay::Step::HideMarker: {
                    const bool show = step == core::overlay::Step::ShowMarker;
                    const auto& marker = snapshot.marker;
                    const std::array<RE::GFxValue, 5> args{ RE::GFxValue(centreX), RE::GFxValue(centreY),
                                                             RE::GFxValue(static_cast<double>(marker.colour)),
                                                             RE::GFxValue(show ? static_cast<double>(marker.alpha) : 0.0),
                                                             RE::GFxValue(show ? static_cast<double>(marker.scale) : 1.0) };
                    movie->InvokeNoReturn("dovahDamage.setHitMarker", args.data(), static_cast<std::uint32_t>(args.size()));
                    break;
                }
                case core::overlay::Step::ShowReadout:
                case core::overlay::Step::HideReadout: {
                    // DDA-45: the fight readout, in the frame's top right corner
                    const bool show = step == core::overlay::Step::ShowReadout;
                    const auto& readout = snapshot.readout;
                    const std::array<RE::GFxValue, 7> args{ RE::GFxValue(readout.value.data()), RE::GFxValue(readout.label.data()),
                                                             RE::GFxValue(readout.labelFont.data()), RE::GFxValue(readout.detail.data()),
                                                             RE::GFxValue(frame.right - 24.0), RE::GFxValue(frame.top + 20.0),
                                                             RE::GFxValue(show ? static_cast<double>(readout.alpha) : 0.0) };
                    movie->InvokeNoReturn("dovahDamage.setReadout", args.data(), static_cast<std::uint32_t>(args.size()));
                    break;
                }
                }
            }
        }
        _rendering.clear(std::memory_order_release);
    }
}
