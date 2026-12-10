#include "pch.h"
#include "Renderer.h"

#include "Api.h"
#include "DamageMenu.h"
#include "FightLog.h"
#include "core/History.h"
#include "GameThread.h"
#include "Healing.h"
#include "SelfTest.h"
#include "core/Crowd.h"
#include "core/Placement.h"

#include <RE/M/Main.h>

// The game thread's half of the overlay: everything that needs an actor, the camera or the UI's state.
// The movie is never touched here; Render (OverlayRender.cpp) draws what this publishes.
namespace dovah
{
    namespace
    {
        // own hits closer than this get kept on screen
        constexpr float kCloseRange = 200.0F;
        constexpr float kCloseRangeInset = 0.08F;
        // hits that sat in the queue through a menu shouldn't pop up afterwards
        constexpr auto kMaxEventAge = std::chrono::seconds(1);
        constexpr RE::FormID kPlayerId = 0x14;
        // DDA-42: numbers over different targets are kept this far apart (movie pixels), moved up by at most three
        // stack steps, and glide there at this many pixels a frame
        constexpr float kSeparateGap = 2.0F;
        constexpr float kSeparateMaxSteps = 3.0F;
        constexpr float kSeparateEase = 6.0F;
        // DDA-45: the readout fades over this once the fight ends
        constexpr float kReadoutFadeSeconds = 1.0F;
        // DDA-47: a preview asked for from any thread, taken by the next prepared frame
        std::atomic<bool> g_previewRequested{ false };
        // preview numbers' own made-up target handles, which no actor has
        constexpr std::uint32_t kPreviewHandle = 0xFFFFFF00;

        // DDA-41: damage the player takes, marked with bMarkPlayerDamage
        [[nodiscard]] bool MarkedTaken(const core::PresentationEvent& event, std::uint32_t target, const core::Config& config) noexcept
        {
            return config.markPlayerDamage && target == kPlayerId && !core::IsHealing(event);
        }

        [[nodiscard]] bool OverlayBlocked() noexcept
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && (ui->GameIsPaused() || ui->IsMenuOpen(RE::MapMenu::MENU_NAME));
        }

        [[nodiscard]] constexpr bool Elemental(core::DamageType type) noexcept
        {
            return type == core::DamageType::Fire || type == core::DamageType::Frost || type == core::DamageType::Shock ||
                   type == core::DamageType::Poison;
        }

        // healing in its colour; fire, frost, shock and poison in theirs; the rest by size when bMagnitudeColours
        [[nodiscard]] std::uint32_t NumberColour(const core::PresentationEvent& event, const core::Config& config) noexcept
        {
            core::Colour colour = event.colour;
            if (core::IsHealing(event)) {
                colour = config.healing;
            } else if (!Elemental(event.type) && config.magnitudeColours) {
                colour = core::ColourForMagnitude(event.amount, event.colour, config.mediumDamage, config.highDamage, config.massiveDamage,
                                                  config.mediumDamageThreshold, config.highDamageThreshold, config.massiveDamageThreshold);
            }
            return colour.ToARGB() & 0x00FFFFFF;
        }

        // what a merge has to match: the type, and whether it's the player's
        [[nodiscard]] std::uint32_t KindOf(const core::PresentationEvent& event) noexcept
        {
            return (static_cast<std::uint32_t>(event.type) << 1) | (event.playerRelated ? 1U : 0U);
        }

        void NextFrame()
        {
            game_thread::Next("the overlay's frame", [] {
                Renderer::GetSingleton().Prepare();
                NextFrame();
            });
        }
    }

    void RequestPreview() noexcept
    {
        g_previewRequested.store(true, std::memory_order_release);
    }

    Renderer& Renderer::GetSingleton() noexcept
    {
        static Renderer instance;
        return instance;
    }

    void Renderer::Start() noexcept
    {
        if (_started) return;
        _started = true;
        NextFrame();
        SKSE::log::info("DovahDamage: the overlay's numbers are worked out on the game thread each frame and drawn from its latest snapshot");
    }

    void Renderer::Clear() noexcept
    {
        for (auto& number : _active) number.active = false;
        _marker = {};
        CombatCapture::GetSingleton().ClearQueue();
        healing::Clear();
    }

    void Renderer::Publish(bool keepNumbers) noexcept
    {
        auto& snapshot = _snapshots.Back();
        snapshot.frame = ++_frame;
        for (std::size_t i = 0; i < _active.size(); ++i) {
            auto& out = snapshot.numbers[i];
            const auto& number = _active[i];
            if (!keepNumbers || !number.active) {
                out.serial = 0;
                continue;
            }
            out.serial = number.serial;
            out.target = number.target;
            out.text = number.text;
            out.label = number.label;
            out.labelFont = number.labelFont;
            out.colour = number.colour;
            out.top = number.event.playerRelated;
        }
        snapshot.marker = keepNumbers ? _marker : core::overlay::Marker{};
        if (!keepNumbers) snapshot.readout.visible = false;
        _snapshots.Publish();
    }

    // DDA-42: numbers over different targets that would overlap on screen move up, target by target with each target's
    // stack as one block, the newer target making way, and glide there a few pixels a frame. Boxes are sized from the text in movie pixels: about 12 a character for the number
    // and 7 for its label at 22 and 13 points, scale 1.
    void Renderer::Separate(bool on) noexcept
    {
        auto& snapshot = _snapshots.Back();
        if (!on) {
            for (auto& number : _active) number.lift = 0.0F;
            return;
        }
        const float width = _frameWidth.load(std::memory_order_relaxed);
        const float height = _frameHeight.load(std::memory_order_relaxed);
        std::array<core::crowd::Box, core::overlay::kSlots> boxes{};
        std::array<std::int64_t, core::overlay::kSlots> rank{};
        float maxScale = 0.0F;
        for (std::size_t i = 0; i < _active.size(); ++i) {
            const auto& number = _active[i];
            const auto& out = snapshot.numbers[i];
            if (!number.active || !out.visible) continue;
            const float textWidth = static_cast<float>(number.text.size()) * 12.0F;
            const float labelWidth = static_cast<float>(core::crowd::TextUnits(number.label)) * 7.0F;
            boxes[i] = { true, number.event.targetHandle, out.x * width + out.dx, out.y * height + out.dy,
                         (std::max)(textWidth, labelWidth) * out.scale, core::crowd::NumberHeight(out.scale, !number.label.empty()) };
            // the oldest target stays where it is
            rank[i] = number.created.time_since_epoch().count();
            maxScale = (std::max)(maxScale, out.scale);
        }
        std::array<float, core::overlay::kSlots> lift{};
        core::crowd::SeparateTargets(boxes, rank, kSeparateGap, kSeparateMaxSteps * core::crowd::kStackStep * (std::max)(maxScale, 1.0F), lift);
        for (std::size_t i = 0; i < _active.size(); ++i) {
            auto& number = _active[i];
            if (!boxes[i].live) {
                number.lift = 0.0F;
                continue;
            }
            number.lift = core::crowd::EaseToward(number.lift, lift[i], kSeparateEase);
            snapshot.numbers[i].dy -= number.lift;
        }
    }

    // DDA-47: the sample burst: a hit of each kind around the screen's centre, every label the settings show, and the hit
    // marker. Nothing goes through the capture queue, so the stats, the fight history and the save never see it.
    void Renderer::AddPreview(const core::Config& config, core::TimePoint now)
    {
        struct Sample
        {
            float x, y, amount;
            core::DamageType type;
            bool critical, sneak, blocked;
            core::BodyPart part;
        };
        static constexpr std::array<Sample, 8> kSamples{ {
            { 0.43F, 0.42F, 24.0F, core::DamageType::Physical, false, false, false, core::BodyPart::Unknown },
            { 0.50F, 0.36F, 312.0F, core::DamageType::Physical, true, true, false, core::BodyPart::Head },
            { 0.57F, 0.42F, 31.0F, core::DamageType::Frost, false, false, false, core::BodyPart::Unknown },
            { 0.40F, 0.52F, 18.0F, core::DamageType::Fire, false, false, false, core::BodyPart::Unknown },
            { 0.60F, 0.52F, 22.0F, core::DamageType::Shock, false, false, false, core::BodyPart::Unknown },
            { 0.47F, 0.58F, 9.0F, core::DamageType::Poison, false, false, false, core::BodyPart::Unknown },
            { 0.53F, 0.58F, 12.0F, core::DamageType::Physical, false, false, true, core::BodyPart::Unknown },
            { 0.50F, 0.68F, 25.0F, core::DamageType::Healing, false, false, false, core::BodyPart::Unknown },
        } };
        for (std::size_t i = 0; i < kSamples.size(); ++i) {
            const auto& sample = kSamples[i];
            auto slot = std::find_if(_active.begin(), _active.end(), [](const ActiveNumber& value) { return !value.active; });
            if (slot == _active.end()) break;
            core::PresentationEvent event;
            event.targetHandle = kPreviewHandle + static_cast<std::uint32_t>(i);
            event.amount = sample.amount;
            event.type = sample.type;
            event.colour = core::ColourFor(sample.type, config.physical, config.fire, config.frost, config.shock, config.poison, config.healing,
                                           config.unknown);
            event.critical = sample.critical;
            event.sneak = sample.sneak;
            event.blocked = sample.blocked;
            event.part = sample.part;
            event.playerRelated = true;
            event.timestamp = now;
            slot->event = event;
            slot->created = now;
            slot->active = true;
            slot->placementLogged = false;
            slot->target = 0;
            slot->lift = 0.0F;
            slot->screen = true;
            slot->screenX = sample.x;
            slot->screenY = sample.y;
            slot->serial = ++_nextSerial == 0 ? ++_nextSerial : _nextSerial;
            slot->text = core::FormatAmount(event.amount);
            slot->label = core::FormatLabels(event.critical, event.sneak, event.part, config.showCriticalLabels, config.showSneakLabels,
                                             config.showLocationLabels, config.language, event.blocked, config.showBlockedLabels);
            slot->colour = NumberColour(event, config);
            slot->labelFont = std::string(core::LabelFont(config.language));
        }
        _previewMarkerUntil = now + std::chrono::milliseconds(static_cast<int>(config.hitMarkerDurationSeconds * 1000.0F));
        SKSE::log::info("DovahDamage: preview numbers shown");
    }

    // DDA-45: the live fight readout: shown while the player's fight lasts, faded out over a second once it ends
    void Renderer::UpdateReadout(const core::Config& config, core::TimePoint now)
    {
        auto& readout = _snapshots.Back().readout;
        readout.visible = false;
        if (!config.showFightReadout) {
            _readoutShown = false;
            return;
        }
        float alpha = config.opacity;
        if (const auto live = fights::Live()) {
            _readoutShown = true;
            _readoutDealt = live->dealt;
            _readoutSeconds = live->seconds;
            _readoutDps = live->dealt / static_cast<double>((std::max)(live->active, core::kMinDpsSeconds));
            _readoutEnded = now;
        } else if (_readoutShown) {
            const float since = std::chrono::duration<float>(now - _readoutEnded).count();
            if (since >= kReadoutFadeSeconds) {
                _readoutShown = false;
                return;
            }
            alpha *= 1.0F - since / kReadoutFadeSeconds;
        } else {
            return;
        }
        readout.visible = true;
        readout.alpha = alpha;
        core::overlay::SetText(readout.value, core::overlay::ReadoutValue(_readoutDps));
        core::overlay::SetText(readout.label, core::Text(config.language, "label.dps"));
        core::overlay::SetText(readout.labelFont, core::LabelFont(config.language));
        core::overlay::SetText(readout.detail, core::overlay::ReadoutDetail(_readoutDealt, _readoutSeconds));
    }

    void Renderer::Prepare() noexcept
    {
        try {
            // the stats move from the hit queue into the counters here, on the game thread
            api::Tick();
            DamageMenu::ReportThreads();
            if (!_enabled) {
                // DHUB-213: no overlay, so the numbers the hit path queued for it are let go each frame
                CombatCapture::GetSingleton().ClearQueue();
                Publish(false);
                return;
            }
            // a load or a menu asked for it, from wherever that happened
            if (_clearRequested.exchange(false, std::memory_order_acq_rel)) Clear();
            const auto config = CombatCapture::GetSingleton().GetConfig();
            // switched off from DovahHub: don't leave numbers frozen on screen
            if (!config.enabled) {
                if (!_disabled) Clear();
                _disabled = true;
                Publish(false);
                return;
            }
            _disabled = false;

            // map has its own camera, so world numbers would land in odd places
            if (OverlayBlocked()) {
                if (!_suspended) Clear();
                CombatCapture::GetSingleton().ClearQueue();
                _suspended = true;
                Publish(false);
                return;
            }
            _suspended = false;

            const auto now = core::Clock::now();
            // healing numbers join the hits' queue before it's flushed
            healing::Update(config, now);
            std::array<core::AggregationResult, 256> results{};
            const auto count = CombatCapture::GetSingleton().Flush(now, results.data(), results.size());

            const auto live = [](const ActiveNumber& value) { return value.active; };
            const auto targetOf = [](const ActiveNumber& value) { return value.event.targetHandle; };
            const auto born = [](const ActiveNumber& value) { return value.created; };
            // a number's words, colour and font, and a new serial so the overlay draws it again
            const auto fill = [&](ActiveNumber& number, std::size_t index, std::string_view why) {
                number.serial = ++_nextSerial == 0 ? ++_nextSerial : _nextSerial;
                number.text = core::FormatAmount(number.event.amount);
                if (MarkedTaken(number.event, number.target, config)) number.text = core::MarkTaken(number.text);
                number.label = core::FormatLabels(number.event.critical, number.event.sneak, number.event.part, config.showCriticalLabels,
                                                  config.showSneakLabels, config.showLocationLabels, config.language, number.event.blocked,
                                                  config.showBlockedLabels);
                number.colour = NumberColour(number.event, config);
                // empty for the game's own font
                number.labelFont = std::string(core::LabelFont(config.language));
                if (config.debugLogging) {
                    SKSE::log::info("DovahDamage: number #{} \"{}\" label=\"{}\" target={:08X} playerRelated={} type={}{}", index, number.text,
                                    number.label, number.target, number.event.playerRelated, core::DamageTypeName(number.event.type), why);
                }
            };

            // DDA-30: numbers that have run out, or whose followed actor is gone, leave before the new hits are placed,
            // so a hit never joins a number that's no longer showing, and the caps and stacks count only what is
            for (auto& number : _active) {
                if (!number.active) continue;
                if (std::chrono::duration<float>(now - number.created).count() >= config.displayDurationSeconds ||
                    (config.followActors && !number.screen && !RE::Actor::LookupByHandle(static_cast<RE::RefHandle>(number.event.targetHandle)))) {
                    number.active = false;
                }
            }

            // DDA-47: Preview numbers, asked for from the tab
            if (g_previewRequested.exchange(false, std::memory_order_acq_rel)) AddPreview(config, now);

            for (std::size_t i = 0; i < count; ++i) {
                const auto& event = results[i].event;
                if (now - event.timestamp > kMaxEventAge) continue;
                const auto target = RE::Actor::LookupByHandle(static_cast<RE::RefHandle>(event.targetHandle));
                if (!target) continue;
                // a target already showing its share: the hit adds to its newest number of the same kind
                const auto merge = core::crowd::MergeInto(_active, event.targetHandle, KindOf(event), config.maxNumbersPerActor, live, targetOf,
                                                          [](const ActiveNumber& value) { return KindOf(value.event); }, born);
                if (merge >= 0) {
                    auto& number = _active[static_cast<std::size_t>(merge)];
                    number.event.amount += event.amount;
                    core::MergeLabels(number.event, event);
                    number.created = now;
                    number.placementLogged = false;
                    fill(number, static_cast<std::size_t>(merge), " (merged)");
                    continue;
                }
                // otherwise its oldest gives way, as before
                const auto makeWay = core::MakeWayFor(_active, event.targetHandle, config.maxNumbersPerActor, live, targetOf, born);
                if (makeWay >= 0) _active[static_cast<std::size_t>(makeWay)].active = false;
                // a full screen makes room for the player's own numbers, at others' expense
                const auto room = core::crowd::GiveWayTo(_active, event.playerRelated, std::min<std::size_t>(config.maxActiveNumbers, _active.size()),
                                                         live, [](const ActiveNumber& value) { return value.event.playerRelated; }, born);
                if (room == -1) {
                    CombatCapture::GetSingleton().RecordDropped();
                    continue;
                }
                if (room >= 0) _active[static_cast<std::size_t>(room)].active = false;
                auto slot = std::find_if(_active.begin(), _active.end(), [](const ActiveNumber& value) { return !value.active; });
                if (slot == _active.end()) {
                    CombatCapture::GetSingleton().RecordDropped();
                    continue;
                }
                slot->event = event;
                slot->created = now;
                slot->anchor = target->GetPosition();
                slot->active = true;
                slot->placementLogged = false;
                slot->target = target->GetFormID();
                slot->lift = 0.0F;
                slot->screen = false;
                fill(*slot, static_cast<std::size_t>(slot - _active.begin()), "");
            }

            const auto marker = CombatCapture::GetSingleton().HitMarkerAt(now);
            _marker.visible = marker.visible;
            _marker.colour = (marker.kill ? config.killMarker : config.hitMarker).ToARGB() & 0x00FFFFFF;
            _marker.alpha = marker.visible ? marker.alpha * config.opacity : 0.0F;
            _marker.scale = marker.scale * config.hitMarkerSize;
            // DDA-47: the preview's marker, white and fading
            if (now < _previewMarkerUntil && config.showHitMarker) {
                const float left = std::chrono::duration<float>(_previewMarkerUntil - now).count() / (std::max)(config.hitMarkerDurationSeconds, 0.01F);
                _marker = { true, config.hitMarker.ToARGB() & 0x00FFFFFF, std::clamp(left, 0.0F, 1.0F) * config.opacity, config.hitMarkerSize };
            }

            auto& snapshot = _snapshots.Back();
            std::array<core::crowd::StackNumber, core::overlay::kSlots> stackNumbers{};
            auto* camera = RE::Main::WorldRootCamera();
            const auto* playerCamera = RE::PlayerCamera::GetSingleton();
            for (std::size_t index = 0; index < _active.size(); ++index) {
                auto& number = _active[index];
                auto& out = snapshot.numbers[index];
                out.visible = false;
                if (!number.active) continue;
                const float elapsed = std::chrono::duration<float>(now - number.created).count();
                if (elapsed >= config.displayDurationSeconds) {
                    number.active = false;
                    continue;
                }
                float across{};
                float down{};
                float distance = 0.0F;
                if (number.screen) {
                    // DDA-47: a preview number, fixed on the screen
                    across = number.screenX;
                    down = number.screenY;
                } else {
                auto position = number.anchor;
                if (config.followActors) {
                    auto actor = RE::Actor::LookupByHandle(static_cast<RE::RefHandle>(number.event.targetHandle));
                    if (!actor) {
                        number.active = false;
                        continue;
                    }
                    position = actor->GetPosition();
                }
                if (!camera) continue;
                position.z += config.offsetZ;
                distance = playerCamera ? position.GetDistance(playerCamera->pos) : 0.0F;
                const bool closeRange = number.event.playerRelated && distance <= kCloseRange;
                const auto logPlacement = [&](std::string_view outcome, float sx, float sy) {
                    if (!config.debugLogging || number.placementLogged) return;
                    number.placementLogged = true;
                    SKSE::log::info("DovahDamage: number #{} {} at ({:.3f},{:.3f} of the frame) distance={:.0f}", index, outcome, sx, sy,
                                    playerCamera ? distance : -1.0F);
                };
                if (!playerCamera || distance > config.renderDistance) {
                    logPlacement("hidden (beyond render distance)", 0.0F, 0.0F);
                    continue;
                }
                float x{}, y{}, depth{};
                const auto& cameraData = camera->GetRuntimeData();
                const auto& cameraData2 = camera->GetRuntimeData2();
                if (!RE::NiCamera::WorldPtToScreenPt3(cameraData.worldToCam, cameraData2.port, position, x, y, depth, 0.0001F) || depth <= 0.0F) {
                    logPlacement("hidden (behind camera)", 0.0F, 0.0F);
                    continue;
                }
                // across and down the movie's visible frame; the overlay maps it to the movie
                across = x;
                down = 1.0F - y;
                if (!std::isfinite(across) || !std::isfinite(down)) continue;
                if (closeRange) {
                    const auto kept = core::KeepInsideFrame(across, down, 0.0F, 0.0F, 1.0F, 1.0F, kCloseRangeInset);
                    if (kept.clamped) logPlacement("kept on screen (close range)", across, down);
                    across = kept.x;
                    down = kept.y;
                }
                const bool onScreen = across >= 0.0F && across <= 1.0F && down >= 0.0F && down <= 1.0F;
                logPlacement(onScreen ? "placed on screen" : "placed off screen", across, down);
                }
                const auto animation = core::EvaluateAnimation(config.animation, elapsed, config.displayDurationSeconds,
                                                               config.fadeDurationSeconds, core::ArcSide(config.alternateArc, number.serial),
                                                               MarkedTaken(number.event, number.target, config));
                // a target's numbers stack upwards, newest at the bottom, the older ones a little fainter
                std::size_t stack = 0;
                for (const auto& other : _active) {
                    if (other.active && &other != &number && other.event.targetHandle == number.event.targetHandle && other.created > number.created) ++stack;
                }
                // DDA-41: standout hits drawn bigger, with fEmphasisScale above 1
                const bool massive = !core::IsHealing(number.event) && number.event.amount >= config.massiveDamageThreshold;
                const float emphasis = core::crowd::EmphasisFactor(number.event.critical, number.event.sneak,
                                                                   number.event.part == core::BodyPart::Head, massive, config.emphasisScale);
                const float scale = animation.scale * config.fontSize / 22.0F * emphasis *
                                    (config.scaleWithDistance ? core::crowd::DistanceScale(distance, config.renderDistance) : 1.0F);
                out.visible = true;
                out.x = across;
                out.y = down;
                out.dx = config.offsetX + animation.x;
                out.dy = config.offsetY + animation.y - static_cast<float>(stack) * core::crowd::kStackStep * scale;
                out.scale = scale;
                out.alpha = animation.alpha * config.opacity * core::crowd::StackAlpha(stack);
                // DDA-48: a bigger number keeps its stack clear; the player's marked numbers drift down, so they're left out
                if (config.emphasisScale > 1.0F && !MarkedTaken(number.event, number.target, config)) {
                    stackNumbers[index] = { true, emphasis > 1.0F, number.event.targetHandle, number.created.time_since_epoch().count(),
                                            number.serial, out.dy, core::crowd::NumberHeight(scale, !number.label.empty()) };
                }
            }
            if (config.emphasisScale > 1.0F) {
                core::crowd::FitEmphasizedStacks(stackNumbers);
                for (std::size_t i = 0; i < stackNumbers.size(); ++i) {
                    if (stackNumbers[i].visible) snapshot.numbers[i].dy = stackNumbers[i].y;
                }
            }
            Separate(config.separateTargets);
            UpdateReadout(config, now);
            Publish(true);
        } catch (...) {
            // never let a frame's work take the pump down
        }
    }
}
