#include "pch.h"
#include "FreezeProbes.h"
#include "PageFolders.h"
#include "DebugSettings.h"

// DHUB-195: moved from main.cpp's hub/FreezeProbes.inc as it was, into a translation unit of its own. The freeze probes (the player's extra-data lock read raw and watched, and the lock tracer).
namespace DovahHub::FreezeProbes
{
    // The names this section used in main.cpp.
    using DovahHub::PageFolders::GetSettingsPath;

    // --- Freeze probe. In-game freezes looked like the game waiting forever to write-lock the
    // player's extra-data lock while a reader was never released. This reads that lock's two
    // words raw (writer thread id; reader count + kLockWrite) so the log names the step that left
    // a reader behind. CommonLib keeps ExtraDataList::GetLock private, so the offset mirrors it
    // (+0x18 on AE 1.6.629+, +0x10 before). A single non-zero reading proves nothing; a leak is a
    // count that stays up across later steps. ---

    std::optional<ExtraLockState> ReadPlayerExtraLock()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return std::nullopt;
        }
        const std::uintptr_t offset =
            REL::Module::get().version().compare(SKSE::RUNTIME_SSE_1_6_629) == std::strong_ordering::less ? 0x10 : 0x18;
        const auto* words = reinterpret_cast<const volatile std::uint32_t*>(
            reinterpret_cast<std::uintptr_t>(&player->extraList) + offset);
        const std::uint32_t lock = words[1];
        return ExtraLockState{ words[0], lock & RE::BSReadWriteLock::kLockCountMask,
            (lock & RE::BSReadWriteLock::kLockWrite) != 0 };
    }

    // --- Lock tracer (debug). The freezes all leave one reader on the player's extra-data lock
    // that's never released, until Actor::EndInterruptPackage waits on it forever. A snapshot
    // can't name the reader, so every read-lock of that lock is recorded as it happens (thread,
    // time, prior lock word, short call stack) in a ring buffer. When the lock watch sees it held
    // for 2 s, the acquire that found it free and everything after is logged as module+offset;
    // the first is the leaker.
    // Hook: BSReadWriteLock::LockForRead (66976 / 68233) starts `push rdi; sub rsp, 20h;
    // mov rdi, rcx` (9 bytes, checked before patching). Those bytes move to a gateway that jumps
    // back past them; a 5-byte jmp at the start goes through a stub to HookedLockForRead.
    // UnlockForRead is an inlined `lock dec`, so releases can't be traced. Off unless [Debug] LockTracer=true
    // in DovahHub.ini turns it off.
    // GetSettingsPath: src/PageFolders.cpp (DHUB-195), named in hub/Portraits.inc.

    struct LockTraceEntry
    {
        std::uint64_t tick = 0;
        std::uint32_t thread = 0;
        std::uint32_t before = 0;
        std::uint16_t frames = 0;
        void* stack[14]{};
        // DHUB-171: the slot number + 1, written last: the dump takes an entry only once its writer finished it.
        std::atomic<std::uint64_t> done{ 0 };
    };
    constexpr std::size_t kLockTraceSize = 8192;
    LockTraceEntry* g_lockTrace = nullptr;
    std::atomic<std::uint64_t> g_lockTraceNext{ 0 };
    std::atomic<std::uintptr_t> g_tracedLock{ 0 };
    using LockForReadFn = void (*)(RE::BSReadWriteLock*);
    LockForReadFn g_lockForReadGateway = nullptr;

    void HookedLockForRead(RE::BSReadWriteLock* a_lock)
    {
        if (g_lockTrace && reinterpret_cast<std::uintptr_t>(a_lock) == g_tracedLock.load(std::memory_order_relaxed)) {
            const auto slot = g_lockTraceNext.fetch_add(1, std::memory_order_relaxed);
            auto& entry = g_lockTrace[slot % kLockTraceSize];
            entry.tick = GetTickCount64();
            entry.thread = GetCurrentThreadId();
            entry.before = reinterpret_cast<const volatile std::uint32_t*>(a_lock)[1];
            entry.frames = RtlCaptureStackBackTrace(1, 14, entry.stack, nullptr);
            entry.done.store(slot + 1, std::memory_order_release);
        }
        g_lockForReadGateway(a_lock);
    }

    // Read at startup, before the rest of the settings (DovahHub.ini [Debug] LockTracer; an older file may have it
    // under another heading).
    bool LockTracerWanted()
    {
        std::ifstream file(GetSettingsPath());
        return DovahHub::DebugSettings::ReadFile(file).lockTracer;
    }

    void InstallLockTracer()
    {
        if (!LockTracerWanted()) {
            logger::info("DovahHub: lock tracer off (DovahHub.ini [Debug] LockTracer=1 turns it on)");
            return;
        }
        static constexpr std::uint8_t kPrologue[] = { 0x40, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xF9 };
        REL::Relocation<std::uintptr_t> target{ RELOCATION_ID(66976, 68233) };
        const auto address = target.address();
        if (std::memcmp(reinterpret_cast<const void*>(address), kPrologue, sizeof(kPrologue)) != 0) {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(address);
            logger::warn("DovahHub: lock tracer not installed: LockForRead starts {:02X} {:02X} {:02X} {:02X} {:02X}, not as expected (another mod's hook?)",
                         bytes[0], bytes[1], bytes[2], bytes[3], bytes[4]);
            return;
        }
        g_lockTrace = new (std::nothrow) LockTraceEntry[kLockTraceSize];
        if (!g_lockTrace) {
            return;
        }
        SKSE::AllocTrampoline(64);
        auto& trampoline = SKSE::GetTrampoline();
        // gateway: the 9 moved bytes, then jmp [rip] to address + 9
        auto* gateway = static_cast<std::uint8_t*>(trampoline.allocate(sizeof(kPrologue) + 14));
        std::memcpy(gateway, kPrologue, sizeof(kPrologue));
        gateway[9] = 0xFF;
        gateway[10] = 0x25;
        std::memset(gateway + 11, 0, 4);
        const std::uint64_t resume = address + sizeof(kPrologue);
        std::memcpy(gateway + 15, &resume, 8);
        // stub: jmp [rip] to the hook (DovahHub.dll may be far away)
        auto* stub = static_cast<std::uint8_t*>(trampoline.allocate(14));
        stub[0] = 0xFF;
        stub[1] = 0x25;
        std::memset(stub + 2, 0, 4);
        const auto hook = reinterpret_cast<std::uint64_t>(&HookedLockForRead);
        std::memcpy(stub + 6, &hook, 8);
        const auto disp = reinterpret_cast<std::intptr_t>(stub) - static_cast<std::intptr_t>(address + 5);
        if (disp < INT32_MIN || disp > INT32_MAX) {
            logger::warn("DovahHub: lock tracer not installed: trampoline out of range");
            return;
        }
        g_lockForReadGateway = reinterpret_cast<LockForReadFn>(gateway);
        // jmp rel32 to the stub, then int3 over the rest of the moved bytes
        std::uint8_t patch[9] = { 0xE9, 0, 0, 0, 0, 0xCC, 0xCC, 0xCC, 0xCC };
        const auto rel = static_cast<std::int32_t>(disp);
        std::memcpy(patch + 1, &rel, 4);
        REL::safe_write(address, patch, sizeof(patch));
        logger::info("DovahHub: lock tracer installed on LockForRead at SkyrimSE+{:X} (LockTracer=true in DovahHub.ini)",
                     address - REL::Module::get().base());
    }

    std::string ModuleAndOffset(const void* a_address)
    {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                static_cast<LPCWSTR>(a_address), &module) || !module) {
            return std::format("{}", a_address);
        }
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(module, path, MAX_PATH);
        const auto name = std::filesystem::path(path).filename().string();
        return std::format("{}+{:X}", name, reinterpret_cast<std::uintptr_t>(a_address) - reinterpret_cast<std::uintptr_t>(module));
    }

    // From the lock watch thread, once per stuck hold.
    void DumpLockTrace()
    {
        if (!g_lockTrace || !g_lockForReadGateway) {
            return;
        }
        const auto end = g_lockTraceNext.load();
        const auto floor = end > kLockTraceSize ? end - kLockTraceSize : 0;
        std::optional<std::uint64_t> start;
        for (auto i = end; i > floor; --i) {
            const auto& entry = g_lockTrace[(i - 1) % kLockTraceSize];
            if (entry.done.load(std::memory_order_acquire) != i) continue;  // DHUB-171: still being written (or overwritten)
            if ((entry.before & RE::BSReadWriteLock::kLockCountMask) == 0 && (entry.before & RE::BSReadWriteLock::kLockWrite) == 0) {
                start = i - 1;
                break;
            }
        }
        if (!start) {
            logger::warn("DovahHub: lock tracer: no recorded read-lock found the lock free ({} recorded)", end);
            return;
        }
        const auto nowTick = GetTickCount64();
        SYSTEMTIME now{};
        GetLocalTime(&now);
        logger::warn("DovahHub: lock tracer: {} read-lock(s) since the player lock was last seen free; the first is the likely leaker",
                     end - *start);
        for (auto i = *start; i < end && i < *start + 24; ++i) {
            const auto& entry = g_lockTrace[i % kLockTraceSize];
            const auto ago = nowTick - entry.tick;
            std::string frames;
            for (std::uint16_t f = 0; f < entry.frames && f < 14; ++f) {
                frames += (f ? " <- " : "") + ModuleAndOffset(entry.stack[f]);
            }
            logger::warn("DovahHub: lock tracer: #{} {} ms before {:02}:{:02}:{:02}, thread {}, lock word before {:X}: {}",
                         i - *start, ago, now.wHour, now.wMinute, now.wSecond, entry.thread, entry.before, frames);
        }
    }

    // --- Lock watch. Some freezes came minutes after a clean close with the lock free at close
    // (a leaked reader). A background thread samples the same two words every 250 ms (plain
    // reads, no engine calls or locks) and logs only holds that last: when first seen (local time,
    // to match other logs), reminders while it lasts, and the release. Brief holds are normal. ---
    void StartPlayerLockWatch()
    {
        static std::atomic_bool started{ false };
        if (started.exchange(true)) {
            return;
        }
        std::thread([]() {
            using namespace std::chrono;
            constexpr auto kSample = milliseconds(250);
            constexpr auto kReportAfter = seconds(2);
            constexpr auto kHeartbeat = minutes(5);

            std::optional<steady_clock::time_point> heldSince;
            SYSTEMTIME heldSinceLocal{};
            bool reported = false;
            seconds nextReminder{ 10 };
            auto lastHeartbeat = steady_clock::now();
            logger::info("DovahHub: lock watch started (player extra lock, sampled every 250 ms)");

            for (;;) {
                std::this_thread::sleep_for(kSample);
                const auto now = steady_clock::now();
                const auto state = ReadPlayerExtraLock();
                const bool held = state && (state->readers != 0 || state->writeLocked);
                if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                    const std::uintptr_t offset =
                        REL::Module::get().version().compare(SKSE::RUNTIME_SSE_1_6_629) == std::strong_ordering::less ? 0x10 : 0x18;
                    g_tracedLock.store(reinterpret_cast<std::uintptr_t>(&player->extraList) + offset, std::memory_order_relaxed);
                }

                if (held) {
                    if (!heldSince) {
                        heldSince = now;
                        GetLocalTime(&heldSinceLocal);
                        reported = false;
                        nextReminder = seconds(10);
                    }
                    const auto heldFor = duration_cast<milliseconds>(now - *heldSince);
                    if (!reported && heldFor >= kReportAfter) {
                        reported = true;
                        logger::warn("DovahHub: lock watch: player extra lock HELD since {:02}:{:02}:{:02}.{:03} ({} ms so far; readers {}, write {}, writer thread {})",
                            heldSinceLocal.wHour, heldSinceLocal.wMinute, heldSinceLocal.wSecond, heldSinceLocal.wMilliseconds,
                            heldFor.count(), state->readers, state->writeLocked, state->writerThread);
                        DumpLockTrace();
                    } else if (reported && heldFor >= nextReminder) {
                        logger::warn("DovahHub: lock watch: player extra lock still HELD after {} s (since {:02}:{:02}:{:02}; readers {}, write {}, writer thread {})",
                            duration_cast<seconds>(heldFor).count(), heldSinceLocal.wHour, heldSinceLocal.wMinute, heldSinceLocal.wSecond,
                            state->readers, state->writeLocked, state->writerThread);
                        nextReminder = nextReminder < seconds(60) ? (nextReminder == seconds(10) ? seconds(30) : seconds(60)) : nextReminder + seconds(60);
                    }
                } else if (heldSince) {
                    if (reported) {
                        logger::info("DovahHub: lock watch: player extra lock released after {} ms",
                            duration_cast<milliseconds>(now - *heldSince).count());
                    }
                    heldSince.reset();
                }

                if (now - lastHeartbeat >= kHeartbeat) {
                    lastHeartbeat = now;
                    logger::info("DovahHub: lock watch alive (player extra lock {})", held ? "held" : "free");
                }
            }
        }).detach();
    }

    // Logs every call (the open task); with a_onlyIfHeld, only a held lock
    // (the loot sink, which runs on every item the player receives).
    void LogPlayerExtraLock(const char* a_step, bool a_onlyIfHeld)  // its default is in the header
    {
        const auto state = ReadPlayerExtraLock();
        if (!state) {
            return;
        }
        const bool held = state->readers != 0 || state->writeLocked;
        if (a_onlyIfHeld && !held) {
            return;
        }
        if (held) {
            logger::warn("DovahHub: freeze probe after {}: player extra lock HELD (readers {}, write {}, writer thread {}, this thread {})",
                a_step, state->readers, state->writeLocked, state->writerThread, GetCurrentThreadId());
        } else {
            logger::info("DovahHub: freeze probe after {}: player extra lock free", a_step);
        }
    }
}
