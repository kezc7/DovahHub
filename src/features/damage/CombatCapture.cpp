#include "pch.h"
#include "CombatCapture.h"
#include "Elements.h"
#include "GameThread.h"
#include "SelfTest.h"

#include <excpt.h>

#include "core/Formatting.h"

namespace dovah
{
    namespace
    {
        constexpr auto kAttributionWindow = std::chrono::milliseconds(300);
        // impact -> damage was 18-31 ms in testing
        constexpr auto kImpactWindow = std::chrono::milliseconds(150);
        // concentration spells tick every frame or two, swings are much further apart
        constexpr auto kStreamGap = std::chrono::milliseconds(150);

        [[nodiscard]] RE::Actor* AsActor(RE::TESObjectREFR* reference) noexcept
        {
            return reference ? reference->As<RE::Actor>() : nullptr;
        }

        // The actor's own record of its last hit (MiddleHighProcessData::lastHitData, CommonLib's layout). A read
        // that faults, from a layout this runtime doesn't share or a record being torn down, comes back empty
        // instead of taking the game down; what is read is only trusted once it names the hit (MatchLastHit).
        __declspec(noinline) bool ReadLastHit(RE::Actor* holder, core::LastHitFacts& out) noexcept
        {
            __try {
                if (!holder) return false;
                auto* process = holder->GetActorRuntimeData().currentProcess;
                if (!process || !process->middleHigh) return false;
                const auto* hit = process->middleHigh->lastHitData;
                if (!hit) return false;
                out.aggressor = hit->aggressor.native_handle();
                out.target = hit->target.native_handle();
                out.weapon = hit->weapon ? hit->weapon->formID : 0;
                out.damage = hit->totalDamage;
                out.x = hit->hitPosition.x;
                out.y = hit->hitPosition.y;
                out.z = hit->hitPosition.z;
                out.flags = hit->flags.underlying();
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        [[nodiscard]] constexpr bool Elemental(core::DamageType type) noexcept
        {
            return type == core::DamageType::Fire || type == core::DamageType::Frost || type == core::DamageType::Shock ||
                   type == core::DamageType::Poison;
        }

    }

    CombatCapture& CombatCapture::GetSingleton() noexcept
    {
        static CombatCapture instance;
        return instance;
    }

    void CombatCapture::Initialise(const core::Config& config)
    {
        {
            std::scoped_lock lock(_lock);
            _config = config;
            _aggregator = core::Aggregator(config.maxQueuedEvents);
        }
        _logHealthDamage = config.debugLogging || config.arrowImpactProbe;
        Reset();
    }

    void CombatCapture::ApplyConfig(const core::Config& config) noexcept
    {
        std::scoped_lock lock(_lock);
        // the queue size is fixed at startup
        const auto queued = _config.maxQueuedEvents;
        _config = config;
        _config.maxQueuedEvents = queued;
        _logHealthDamage = config.debugLogging || config.arrowImpactProbe;
    }

    core::Config CombatCapture::GetConfig() const noexcept
    {
        std::scoped_lock lock(_lock);
        return _config;
    }

    void CombatCapture::Reset() noexcept
    {
        std::scoped_lock lock(_lock);
        for (auto& hit : _pending) hit = {};
        _nextPending = 0;
        _aggregator.Clear();
        _ticks.Clear();
        _impacts.Clear();
        _streams.Clear();
        _hitMarker.Clear();
        _statsHead = 0;
        _statsCount = 0;
        _usedHits = {};
        _nextUsed = 0;
        _recentTargets = {};
        _nextRecent = 0;
        _damageOverTime.Clear();
        {
            // DHUB-233: the first weapon hits of a session are logged (kLastHitLogFirst), not the first after every
            // loading screen, so the count outlives a reset
            const auto weaponHits = _lastHits.weaponHits;
            _lastHits = {};
            _lastHits.weaponHits = weaponHits;
        }
        _diagnostics = {};
        ++_generation;
    }

    void CombatCapture::OnHit(const RE::TESHitEvent& event) noexcept
    {
        auto* target = AsActor(event.target.get());
        if (!target) return;
        std::scoped_lock lock(_lock);
        auto& slot = _pending[_nextPending++ % _pending.size()];
        slot.target = target->GetHandle();
        slot.aggressor = {};
        if (auto* aggressor = AsActor(event.cause.get())) slot.aggressor = aggressor->GetHandle();
        slot.source = event.source;
        slot.projectile = event.projectile;
        slot.flags = event.flags;
        slot.timestamp = core::Clock::now();
        slot.valid = true;
    }

    CombatCapture::PendingHit* CombatCapture::FindPending(RE::ActorHandle target, std::uint32_t attacker, core::TimePoint now) noexcept
    {
        PendingHit* result = nullptr;
        for (auto& hit : _pending) {
            if (!hit.valid) continue;
            if (now - hit.timestamp > kAttributionWindow) {
                hit.valid = false;
                continue;
            }
            if (!core::EventFits(hit.target.native_handle(), hit.aggressor.native_handle(), target.native_handle(), attacker)) continue;
            if (!result || hit.timestamp > result->timestamp) result = &hit;
        }
        return result;
    }

    bool CombatCapture::ShouldShow(RE::Actor* target, RE::Actor* aggressor) const noexcept
    {
        if (!_config.enabled || !target) return false;
        auto* player = RE::PlayerCharacter::GetSingleton();
        const bool targetIsPlayer = target == player;
        const bool aggressorIsPlayer = aggressor == player;
        const bool targetIsFollower = !targetIsPlayer && target->IsPlayerTeammate();
        const bool aggressorIsFollower = aggressor && !aggressorIsPlayer && aggressor->IsPlayerTeammate();

        if (targetIsPlayer) return _config.showDamageTakenByPlayer;
        if (aggressorIsPlayer) return _config.showPlayerDamage;
        if (targetIsFollower || aggressorIsFollower) return _config.showFollowerDamage;
        return _config.showNpcVsNpcDamage;
    }

    DamageInfo CombatCapture::OnHealthDamage(RE::Actor* target, RE::Actor* attacker, float rawAmount) noexcept
    {
        // AE passes damage as a negative health delta
        const float amount = std::abs(rawAmount);
        if (_logHealthDamage && target) {
            SKSE::log::info("DovahDamage: HandleHealthDamage target={:08X} attacker={:08X} raw={}",
                            target->GetFormID(), attacker ? attacker->GetFormID() : 0, rawAmount);
        }
        // this runs before the original, so dead here means it was already a corpse
        if (!(amount > 0.0F) || !std::isfinite(amount) || !target || target->IsDead()) return {};
        selftest::NoteHit(target, attacker);

        const auto now = core::Clock::now();
        const RE::ActorHandle targetHandle = target->GetHandle();
        const auto sourceHandle = attacker ? attacker->GetHandle().native_handle() : 0;
        auto* player = RE::PlayerCharacter::GetSingleton();
        // the game's own record of the hit, on the target or the attacker, for a crit label
        std::array<core::LastHitFacts, 2> records{};
        std::array<bool, 2> readable{};
        readable[0] = ReadLastHit(target, records[0]);
        readable[1] = attacker && ReadLastHit(attacker, records[1]);
        // DDA-35: the last-hit lines are worked out under _lock and written once it's released, since the log
        // flushes every line. Made before the lock, so it's destroyed, and writes, after the lock is let go.
        struct LaterLines
        {
            std::array<std::string, 3> lines;
            std::size_t count = 0;
            void Add(std::string line) noexcept
            {
                if (count < lines.size()) lines[count++] = std::move(line);
            }
            ~LaterLines()
            {
                for (std::size_t i = 0; i < count; ++i) {
                    try {
                        SKSE::log::info("{}", lines[i]);
                    } catch (...) {
                    }
                }
            }
        } later;
        std::scoped_lock lock(_lock);
        // DoT ticks are summed anyway. Letting them in here would make every swing
        // on a burning target look like part of a stream.
        const bool streaming = amount >= _config.minimumDamage &&
                               _streams.Touch(targetHandle.native_handle(), sourceHandle, now, kStreamGap);
        auto* hit = FindPending(targetHandle, sourceHandle, now);
        const DamageInfo info{ streaming, hit ? hit->source : RE::FormID{} };
        // healing numbers watch whoever the player is fighting
        if (attacker && attacker == player && target != player) {
            _recentTargets[_nextRecent++ % _recentTargets.size()] = { targetHandle.native_handle(), now };
        }
        if (!ShouldShow(target, attacker)) {
            if (hit) hit->valid = false;
            return info;
        }
        ++_diagnostics.eventsCaptured;

        core::PresentationEvent presentation;
        presentation.targetHandle = targetHandle.native_handle();
        presentation.sourceHandle = sourceHandle;
        presentation.amount = amount;
        // The hit's weapon or spell, from the game's records: a weapon is physical (a staff is its spell's),
        // and a spell, scroll, enchantment or poison has an element only when all of its damage shares one.
        // A hit with no matched event, or a source the table doesn't know, stays unknown.
        const auto element = hit ? elements::Table().Find(hit->source) : core::ElementInfo{};
        // its later ticks arrive without an event; they take this element while its own effect lasts, and a burn
        // some mod adds after it takes it too, for a short linger (DDA-18). A hit's own element always wins.
        presentation.type = core::ElementForDamage(_damageOverTime, targetHandle.native_handle(), sourceHandle, hit != nullptr, element, now);
        if (!_config.showElementalDamage && Elemental(presentation.type)) presentation.type = core::DamageType::Unknown;
        presentation.critical = false;
        if (hit && attacker && presentation.type == core::DamageType::Physical) {
            // Fails safe: CRIT only from a record that names this hit. Anything unreadable or different is no label.
            const bool logIt = ++_lastHits.weaponHits <= core::kLastHitLogFirst || _config.debugLogging;
            const auto targetKey = targetHandle.native_handle();
            auto used = std::find_if(_usedHits.begin(), _usedHits.end(), [targetKey](const auto& entry) { return entry.first == targetKey; });
            const core::LastHitFacts* usedFacts = used != _usedHits.end() ? &used->second : nullptr;
            constexpr std::array<const char*, 2> kHolder{ "target's", "attacker's" };
            for (std::size_t i = 0; i < records.size(); ++i) {
                if (!readable[i]) {
                    if (logIt) {
                        later.Add(std::format("DovahDamage: last-hit record, hit #{} on {:08X} by {:08X} with {:08X}: the {} record is unreadable or empty",
                                              _lastHits.weaponHits, target->GetFormID(), attacker->GetFormID(), hit->source, kHolder[i]));
                    }
                    continue;
                }
                ++_lastHits.read;
                const auto& facts = records[i];
                const auto match = core::MatchLastHit(facts, sourceHandle, targetKey, hit->source, usedFacts);
                if (logIt) {
                    later.Add(std::format("DovahDamage: last-hit record, hit #{} on {:08X} by {:08X} with {:08X}: the {} record says aggressor {:08X} "
                                          "(expected {:08X}), target {:08X} (expected {:08X}), weapon {:08X}, damage {:.1f} (this hit {:.1f}), "
                                          "flags {:08X}, at ({:.0f},{:.0f},{:.0f}): {}{}",
                                          _lastHits.weaponHits, target->GetFormID(), attacker->GetFormID(), hit->source, kHolder[i], facts.aggressor,
                                          sourceHandle, facts.target, targetKey, facts.weapon, facts.damage, amount, facts.flags, facts.x, facts.y, facts.z,
                                          core::LastHitMatchName(match),
                                          match == core::LastHitMatch::Matched ? ((facts.flags & core::kHitCritical) != 0 ? ", critical" : ", not critical") : ""));
                }
                if (match != core::LastHitMatch::Matched) continue;
                ++_lastHits.matched;
                presentation.critical = (facts.flags & core::kHitCritical) != 0;
                if (presentation.critical) ++_lastHits.critical;
                // one entry per target, so the record checked next time is this one
                if (used != _usedHits.end()) {
                    used->second = facts;
                } else {
                    _usedHits[_nextUsed++ % _usedHits.size()] = { targetKey, facts };
                }
                break;
            }
            if (logIt && _lastHits.weaponHits == core::kLastHitLogFirst && !_config.debugLogging) {
                later.Add(std::format("DovahDamage: last-hit records: {} weapon hits, {} records read, {} matched, {} critical; "
                                      "later hits are logged only with bDebugLogging",
                                      _lastHits.weaponHits, _lastHits.read, _lastHits.matched, _lastHits.critical));
            }
        }
        presentation.sneak = hit && hit->flags.all(RE::TESHitEvent::Flag::kSneakAttack);
        presentation.blocked = hit && hit->flags.all(RE::TESHitEvent::Flag::kHitBlocked);
        presentation.playerRelated = attacker == player || target == player;
        if (_config.showLocationLabels && attacker && attacker == RE::PlayerCharacter::GetSingleton()) {
            presentation.part = _impacts.Take(target->GetFormID(), attacker->GetFormID(), now, kImpactWindow);
        }
        presentation.timestamp = now;

        const auto& c = _config;
        presentation.colour = core::ColourFor(presentation.type, c.physical, c.fire, c.frost, c.shock, c.poison, c.healing, c.unknown);
        // the first slice of a stream shows straight away, the rest get summed
        const bool summed = presentation.amount < c.minimumDamage || streaming;
        if (!(summed ? _ticks.Add(presentation) : _aggregator.Enqueue(presentation))) {
            ++_diagnostics.eventsDropped;
        } else {
            selftest::NoteQueued(target, attacker, presentation.type);
        }
        _diagnostics.peakQueueDepth = (std::max)(_diagnostics.peakQueueDepth, _aggregator.QueueDepth());
        if (hit) hit->valid = false;
        return info;
    }

    void CombatCapture::AfterHealthDamage(RE::Actor* target, RE::Actor* attacker, float rawAmount, bool targetWasDead,
                                          const DamageInfo& info) noexcept
    {
        const float amount = std::abs(rawAmount);
        // hitting a corpse isn't a kill, and doesn't count
        if (!target || targetWasDead || !(amount > 0.0F) || !std::isfinite(amount)) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        const float health = target->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
        const bool kill = health <= 0.0F || target->IsDead();
        const bool targetIsFollower = target != player && target->IsPlayerTeammate();
        const bool attackerIsFollower = attacker && attacker != player && attacker->IsPlayerTeammate();

        const bool streaming = info.streaming;
        // the player's own hits on others move the hit marker
        const bool forMarker = player && attacker == player && target != player;
        bool marked = false;
        bool logging = false;
        bool continuous = false;
        bool shown = true;
        // one lock for the stats record and the marker (DDA-35)
        {
            std::scoped_lock lock(_lock);
            if (_statsCount < _stats.size()) {
                _stats[(_statsHead + _statsCount++) % _stats.size()] =
                    StatRecord{ target->GetFormID(), attacker ? attacker->GetFormID() : 0, info.source, amount, kill,
                                target == player, attacker && attacker == player, targetIsFollower, attackerIsFollower,
                                core::Clock::now() };
            }
            if (forMarker && _config.enabled && _config.showHitMarker) {
                marked = true;
                logging = _config.debugLogging;
                // DoT ticks and concentration slices land every frame, so they pulse it about once a second
                continuous = streaming || amount < (std::max)(_config.minimumDamage, 1.0F);
                if (kill || !continuous) {
                    _hitMarker.Trigger(kill, core::Clock::now(), _config.hitMarkerDurationSeconds);
                } else {
                    shown = _hitMarker.Pulse(core::Clock::now(), _config.hitMarkerDurationSeconds);
                }
            }
        }

        if (!marked) return;
        if (logging && (std::abs(rawAmount) >= 1.0F || shown)) {
            SKSE::log::info("DovahDamage: hit marker target={:08X} raw={} healthAfter={} kill={} streaming={} continuous={} shown={}",
                            target->GetFormID(), rawAmount, health, kill, streaming, continuous, shown);
        }
    }

    core::HitMarkerFrame CombatCapture::HitMarkerAt(core::TimePoint now) const noexcept
    {
        std::scoped_lock lock(_lock);
        return _hitMarker.Evaluate(now, _config.hitMarkerDurationSeconds, _config.hitMarkerStartScale);
    }

    void CombatCapture::OnArrowImpact(std::uint32_t targetFormID, std::uint32_t shooterFormID, core::BodyPart part) noexcept
    {
        std::scoped_lock lock(_lock);
        _impacts.Record(targetFormID, shooterFormID, part, core::Clock::now());
    }

    std::size_t CombatCapture::Flush(core::TimePoint now, core::AggregationResult* output, std::size_t capacity) noexcept
    {
        std::scoped_lock lock(_lock);
        std::array<core::PresentationEvent, core::TickAccumulator::kCapacity> ticks{};
        const auto window = std::chrono::milliseconds(static_cast<std::int64_t>(_config.smallDamageWindowMs));
        const auto released = _ticks.Collect(now, window, (std::max)(_config.minimumDamage, 0.5F), window * 4, ticks.data(),
                                             ticks.size());
        for (std::size_t i = 0; i < released; ++i) {
            // stamp with the release time or a long window makes them look stale
            ticks[i].timestamp = now;
            if (!_aggregator.Enqueue(ticks[i])) ++_diagnostics.eventsDropped;
        }
        return _aggregator.Flush(now, _config.aggregation,
                                 std::chrono::milliseconds(static_cast<std::int64_t>(_config.aggregationWindowMs)),
                                 _config.maxEventsPerFrame, output, capacity);
    }

    bool CombatCapture::QueueHealing(const core::PresentationEvent& event) noexcept
    {
        std::scoped_lock lock(_lock);
        if (!_config.enabled || !_config.showHealing) return false;
        if (!_aggregator.Enqueue(event)) {
            ++_diagnostics.eventsDropped;
            return false;
        }
        ++_diagnostics.eventsCaptured;
        return true;
    }

    std::size_t CombatCapture::RecentTargets(RE::RefHandle* output, std::size_t capacity, core::TimePoint now, core::Duration window) const noexcept
    {
        std::scoped_lock lock(_lock);
        std::size_t count = 0;
        for (std::size_t back = 1; back <= _recentTargets.size() && count < capacity; ++back) {
            const auto& [handle, when] = _recentTargets[(_nextRecent + _recentTargets.size() - back) % _recentTargets.size()];
            if (handle == 0 || now - when > window) continue;
            if (std::find(output, output + count, handle) != output + count) continue;
            output[count++] = handle;
        }
        return count;
    }

    LastHitStats CombatCapture::GetLastHitStats() const noexcept
    {
        std::scoped_lock lock(_lock);
        return _lastHits;
    }

    std::size_t CombatCapture::TakeStats(StatRecord* output, std::size_t capacity) noexcept
    {
        std::scoped_lock lock(_lock);
        std::size_t count = 0;
        while (count < capacity && _statsCount > 0) {
            output[count++] = _stats[_statsHead];
            _statsHead = (_statsHead + 1) % _stats.size();
            --_statsCount;
        }
        return count;
    }

    void CombatCapture::ClearQueue() noexcept
    {
        std::scoped_lock lock(_lock);
        _aggregator.Clear();
        _ticks.Clear();
    }

    void CombatCapture::RecordDropped() noexcept
    {
        std::scoped_lock lock(_lock);
        ++_diagnostics.eventsDropped;
    }

    RE::BSEventNotifyControl HitEventSink::ProcessEvent(const RE::TESHitEvent* event,
                                                        RE::BSTEventSource<RE::TESHitEvent>*)
    {
        // the game's own event: only the hit is read here, and queued for the game thread
        if (!game_thread::OnIt()) game_thread::WarnOff("the TESHitEvent sink");
        if (event) CombatCapture::GetSingleton().OnHit(*event);
        return RE::BSEventNotifyControl::kContinue;
    }

    namespace
    {
        // the game's own call on the actor being hit: the hit is read here and queued for the game thread
        void NoteThread() noexcept
        {
            if (!game_thread::OnIt()) game_thread::WarnOff("the HandleHealthDamage hook");
        }
    }

    void ActorDamageHook::ActorThunk(RE::Actor* target, RE::Actor* attacker, float amount) noexcept
    {
        NoteThread();
        const bool wasDead = target && target->IsDead();
        const auto info = CombatCapture::GetSingleton().OnHealthDamage(target, attacker, amount);
        if (ActorOriginal) ActorOriginal(target, attacker, amount);
        CombatCapture::GetSingleton().AfterHealthDamage(target, attacker, amount, wasDead, info);
    }

    void ActorDamageHook::CharacterThunk(RE::Character* target, RE::Actor* attacker, float amount) noexcept
    {
        NoteThread();
        const bool wasDead = target && target->IsDead();
        const auto info = CombatCapture::GetSingleton().OnHealthDamage(target, attacker, amount);
        if (CharacterOriginal) CharacterOriginal(target, attacker, amount);
        CombatCapture::GetSingleton().AfterHealthDamage(target, attacker, amount, wasDead, info);
    }

    void ActorDamageHook::PlayerThunk(RE::PlayerCharacter* target, RE::Actor* attacker, float amount) noexcept
    {
        NoteThread();
        const bool wasDead = target && target->IsDead();
        const auto info = CombatCapture::GetSingleton().OnHealthDamage(target, attacker, amount);
        if (PlayerOriginal) PlayerOriginal(target, attacker, amount);
        CombatCapture::GetSingleton().AfterHealthDamage(target, attacker, amount, wasDead, info);
    }

    void ActorDamageHook::Install() noexcept
    {
        if (Installed) return;
        // Each class has its own vtable. Keep separate originals so other
        // plugins' hooks on any of them stay chained.
        const auto installActor = [] {
            REL::Relocation<std::uintptr_t> table{ RE::Actor::VTABLE[0] };
            ActorOriginal = reinterpret_cast<ActorFunction>(table.write_vfunc(0x104, ActorThunk));
        };
        const auto installCharacter = [] {
            REL::Relocation<std::uintptr_t> table{ RE::Character::VTABLE[0] };
            CharacterOriginal = reinterpret_cast<CharacterFunction>(table.write_vfunc(0x104, CharacterThunk));
        };
        const auto installPlayer = [] {
            REL::Relocation<std::uintptr_t> table{ RE::PlayerCharacter::VTABLE[0] };
            PlayerOriginal = reinterpret_cast<PlayerFunction>(table.write_vfunc(0x104, PlayerThunk));
        };
        installActor();
        installCharacter();
        installPlayer();
        Installed = ActorOriginal != nullptr || CharacterOriginal != nullptr || PlayerOriginal != nullptr;
        SKSE::log::info("DovahDamage: HandleHealthDamage hook {}", Installed ? "installed" : "not installed");
    }
}
