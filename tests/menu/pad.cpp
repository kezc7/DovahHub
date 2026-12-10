#include "features/menu/core/HookSite.h"
#include "features/menu/core/PadGate.h"
#include <array>
#include <cstdio>
#include <cstring>
#include <vector>

namespace
{
    using namespace DovahMenu::Core::Pad;

    struct Frame
    {
        std::vector<Press> presses;
        std::vector<Decision> decisions;
        Replay replay = Replay::None;
    };

    // One input frame through the gate, as the dispatch hook runs it.
    Frame Run(Gate& a_gate, bool a_eligible, std::uint32_t a_second, std::vector<Press> a_presses)
    {
        Frame frame;
        bool backDown = false;
        for (const auto& press : a_presses) {
            backDown = backDown || (press.button == kBack && press.down);
        }
        a_gate.Begin(a_eligible, a_second, backDown);
        for (const auto& press : a_presses) {
            frame.decisions.push_back(a_gate.Feed(press));
        }
        frame.presses = std::move(a_presses);
        frame.replay = a_gate.TakeReplay();
        return frame;
    }

    Press Down(std::uint32_t a_button) { return { a_button, true, true }; }
    Press Held(std::uint32_t a_button) { return { a_button, true, false }; }
    Press Up(std::uint32_t a_button) { return { a_button, false, false }; }
}

int RunPadTests()
{
    int failures = 0;
    const auto check = [&](bool ok, const char* label) { if (!ok) { ++failures; std::printf("FAIL pad: %s\n", label); } };

    // A Back tap with the combo on: the press is held back, then handed to the game on release.
    {
        Gate gate;
        auto f = Run(gate, true, kStart, { Down(kBack) });
        check(f.decisions[0].swallow && !f.decisions[0].toggleHub && f.replay == Replay::None, "Back press waits for a possible combo");
        f = Run(gate, true, kStart, { Held(kBack) });
        check(f.decisions[0].swallow, "held Back stays back while it may still start the combo");
        f = Run(gate, true, kStart, { Up(kBack) });
        check(f.decisions[0].swallow && f.replay == Replay::Down, "Back released alone reaches the game as a press");
        f = Run(gate, true, kStart, {});
        check(f.replay == Replay::Up, "the replayed press gets its release on the next frame");
        f = Run(gate, true, kStart, {});
        check(f.replay == Replay::None && !gate.Withholding(), "nothing more is replayed or withheld");
    }

    // Back held, then Start: the hub toggles, and neither button reaches the game.
    {
        Gate gate;
        Run(gate, true, kStart, { Down(kBack) });
        auto f = Run(gate, true, kStart, { Held(kBack), Down(kStart) });
        check(f.decisions[1].toggleHub && f.decisions[1].swallow, "Start completes Back+Start");
        f = Run(gate, true, kStart, { Held(kBack), Held(kStart) });
        check(f.decisions[0].swallow && f.decisions[1].swallow, "both buttons stay hidden while held");
        f = Run(gate, true, kStart, { Up(kStart), Up(kBack) });
        check(f.decisions[0].swallow && f.decisions[1].swallow && f.replay == Replay::None, "releasing a used combo hands the game nothing");
        f = Run(gate, true, kStart, {});
        check(f.replay == Replay::None && !gate.Withholding(), "the combo leaves no state behind");
    }

    // Both edges in one frame, the second button listed first.
    {
        Gate gate;
        auto f = Run(gate, true, kStart, { Down(kStart), Down(kBack) });
        check(f.decisions[0].toggleHub && f.decisions[0].swallow && f.decisions[1].swallow, "simultaneous Start and Back still make the combo");
    }

    // Back+Y: Y completes it, Start does not.
    {
        Gate gate;
        Run(gate, true, kY, { Down(kBack) });
        auto f = Run(gate, true, kY, { Held(kBack), Down(kStart) });
        check(!f.decisions[1].toggleHub && !f.decisions[1].swallow, "Start passes through when the combo is Back+Y");
        f = Run(gate, true, kY, { Held(kBack), Down(kY) });
        check(f.decisions[1].toggleHub, "Y completes Back+Y");
    }

    // Combo off, or the hub cannot open (main menu, another menu): Back is the game's at once.
    {
        Gate gate;
        auto f = Run(gate, false, kStart, { Down(kBack) });
        check(!f.decisions[0].swallow, "Back press passes through when the combo is not available");
        f = Run(gate, false, kStart, { Up(kBack) });
        check(!f.decisions[0].swallow && f.replay == Replay::None, "its release passes through and nothing is replayed");
    }

    // Alt-tab in the middle of a combo: the releases happen while the game is not reading the pad.
    {
        Gate gate;
        Run(gate, true, kStart, { Down(kBack) });
        Run(gate, true, kStart, { Held(kBack), Down(kStart) });
        // No release events arrive. Back in the game, Start is pressed on its own (the pause menu).
        auto f = Run(gate, true, kStart, { Down(kStart) });
        check(!f.decisions[0].swallow && !f.decisions[0].toggleHub, "a fresh Start press after a lost release reaches the game");
        f = Run(gate, true, kStart, { Down(kBack) });
        check(f.decisions[0].swallow && gate.Withholding(), "a fresh Back press after a lost release can start a new combo");
        f = Run(gate, true, kStart, { Up(kBack) });
        check(f.replay == Replay::Down, "and released alone it reaches the game");
    }
    {
        Gate gate;
        Run(gate, true, kStart, { Down(kBack) });
        Run(gate, true, kStart, { Held(kBack), Down(kStart) });
        gate.Reset();  // the hook saw the game lose focus, or a long gap between frames
        check(!gate.Withholding(), "losing focus clears what the combo was holding");
        auto f = Run(gate, true, kStart, { Held(kStart) });
        check(!f.decisions[0].swallow, "after a reset, held events pass through");
    }
    {
        // Back withheld, then focus lost: Start afterwards must not complete a combo Back is not part of.
        Gate gate;
        Run(gate, true, kStart, { Down(kBack) });
        gate.Reset();
        auto f = Run(gate, true, kStart, { Down(kStart) });
        check(!f.decisions[0].toggleHub && !f.decisions[0].swallow, "no combo from a Back press lost to a focus change");
    }
    {
        // A replayed press keeps its release through a reset, so the game never thinks Back is held.
        Gate gate;
        Run(gate, true, kStart, { Down(kBack) });
        Run(gate, true, kStart, { Up(kBack) });
        gate.Reset();
        auto f = Run(gate, true, kStart, {});
        check(f.replay == Replay::Up, "the replayed Back still gets its release after a reset");
    }

    // Start alone never toggles and is never swallowed.
    {
        Gate gate;
        auto f = Run(gate, true, kStart, { Down(kStart) });
        check(!f.decisions[0].toggleHub && !f.decisions[0].swallow, "Start alone is the game's");
    }

    // DMN-18: the gate keeps nothing but Back and the combo's second button, and says which kind it kept.
    {
        Gate gate;
        for (const auto button : { 0x0001u, 0x0002u, 0x0100u, 0x0200u, kA, 0x2000u, 0x4000u, kY, 0x0009u, 0x000Au }) {
            for (const auto& press : { Down(button), Held(button), Up(button) }) {
                const auto f = Run(gate, true, kStart, { press });
                check(!f.decisions[0].swallow && f.decisions[0].kept == Kept::None, "other buttons always reach the game");
            }
        }
        // Mid-combo too: Back held for the combo does not keep RB, A or the sticks' clicks from the game.
        Run(gate, true, kStart, { Down(kBack) });
        auto f = Run(gate, true, kStart, { Held(kBack), Down(0x0200), Down(kA), Down(0x0040) });
        check(f.decisions[0].kept == Kept::Withheld && !f.decisions[1].swallow && !f.decisions[2].swallow && !f.decisions[3].swallow,
              "while Back waits for the combo, every other button passes");
        f = Run(gate, true, kStart, { Up(kBack) });
        check(f.decisions[0].kept == Kept::Withheld && f.replay == Replay::Down, "a Back tap is withheld, not dropped");
        Run(gate, true, kStart, {});
    }
    {
        Gate gate;
        Run(gate, true, kStart, { Down(kBack) });
        auto f = Run(gate, true, kStart, { Held(kBack), Down(kStart) });
        check(f.decisions[1].kept == Kept::Combo && f.decisions[1].toggleHub, "the combo's Start is kept as the combo's");
        f = Run(gate, true, kStart, { Held(kBack), Held(kStart) });
        check(f.decisions[0].kept == Kept::Combo && f.decisions[1].kept == Kept::Combo, "held combo buttons are the combo's");
    }
    {
        // The combo fired, then both releases were lost (a load): after kQuietFrames frames without any
        // event from those buttons the gate forgets them, and later Back and Start presses are the game's.
        Gate gate;
        Run(gate, true, kStart, { Down(kBack) });
        Run(gate, true, kStart, { Held(kBack), Down(kStart) });
        for (int i = 0; i < kQuietFrames; ++i) {
            Run(gate, true, kStart, {});
        }
        check(gate.Withholding() && !gate.TakeWentQuiet(), "a short silence keeps the combo state");
        Run(gate, true, kStart, {});
        check(!gate.Withholding() && gate.TakeWentQuiet() && !gate.TakeWentQuiet(), "silence past kQuietFrames clears it, reported once");
        auto f = Run(gate, false, kStart, { Down(kStart) });
        check(!f.decisions[0].swallow, "Start after a lost combo release reaches the game");
        f = Run(gate, false, kStart, { Held(kBack) });
        check(!f.decisions[0].swallow, "a held Back after a lost combo release reaches the game");
    }
    {
        // Held buttons repeat every frame, so a long hold is never mistaken for silence.
        Gate gate;
        Run(gate, true, kStart, { Down(kBack) });
        Run(gate, true, kStart, { Held(kBack), Down(kStart) });
        for (int i = 0; i < kQuietFrames * 4; ++i) {
            Run(gate, true, kStart, { Held(kBack), Held(kStart) });
        }
        check(gate.Withholding() && !gate.TakeWentQuiet(), "a combo held down for a while stays the combo's");
        auto f = Run(gate, true, kStart, { Up(kStart), Up(kBack) });
        check(f.decisions[0].swallow && f.decisions[1].swallow && !gate.Withholding(), "and its releases are still kept");
    }
    {
        // A load resets the gate (Input::GameLoading): nothing held before it is kept after it.
        Gate gate;
        Run(gate, true, kStart, { Down(kBack) });
        gate.Reset();
        auto f = Run(gate, false, kStart, { Up(kBack) });
        check(!f.decisions[0].swallow && f.replay == Replay::None, "a Back release after a load reset is the game's");
    }
    return failures;
}

int RunHookSiteTests()
{
    using namespace DovahMenu::Core::Hook;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) { if (!ok) { ++failures; std::printf("FAIL hook site: %s\n", label); } };
    const std::uintptr_t imageBegin = 0x140000000, imageEnd = 0x143000000;
    const std::uintptr_t site = 0x140CD8FBB;  // 1.6.1170: ID 68617 (RVA CD8F40) + 0x7B
    const std::uintptr_t dispatch = 0x140CD9E00;  // 1.6.1170: ID 68655
    const auto call = [&](std::uintptr_t a_target) {
        std::uint8_t bytes[5]{ 0xE8 };
        const auto displacement = static_cast<std::int32_t>(static_cast<std::intptr_t>(a_target) - static_cast<std::intptr_t>(site + 5));
        std::memcpy(bytes + 1, &displacement, 4);
        return std::to_array(bytes);
    };
    auto bytes = call(dispatch);
    check(CallTarget(site, bytes.data()) == dispatch, "rel32 target decodes forwards");
    check(Classify(site, bytes.data(), imageBegin, imageEnd, dispatch) == Site::Expected, "the expected dispatch call installs");
    bytes = call(0x140001000);
    check(CallTarget(site, bytes.data()) == 0x140001000, "rel32 target decodes backwards");
    check(Classify(site, bytes.data(), imageBegin, imageEnd, dispatch) == Site::Unexpected, "a call to another game function is refused");
    check(!Installable(Site::Unexpected), "Unexpected is not installable");
    bytes = call(imageEnd + 0x10000);  // a trampoline just past the image, where SKSE allocates them
    check(Classify(site, bytes.data(), imageBegin, imageEnd, dispatch) == Site::Chained, "another plugin's detour is chained after");
    check(Installable(Site::Chained), "Chained is installable");
    bytes = call(dispatch);
    check(Classify(site, bytes.data(), imageBegin, imageEnd, 0) == Site::Unverified, "no expected target: inside the game is unverified");
    std::array<std::uint8_t, 5> notCall{ 0x48, 0x8B, 0xCE, 0x90, 0x90 };
    check(Classify(site, notCall.data(), imageBegin, imageEnd, dispatch) == Site::NotACall && !Installable(Site::NotACall), "a non-call byte is refused");

    // FollowJumps: from a call target to the detour's own code (which DLL hooked the call).
    {
        std::array<std::uint8_t, 64> memory{};
        const std::uintptr_t base = 0x7FF700000000;
        const auto read = [&](std::uintptr_t a_at, std::size_t a_count) -> const std::uint8_t* {
            return a_at >= base && a_at + a_count <= base + memory.size() ? memory.data() + (a_at - base) : nullptr;
        };
        // base: FF 25 00000000 <base+16>   (an SKSE trampoline)
        memory[0] = 0xFF; memory[1] = 0x25;
        const std::uint64_t second = base + 16;
        std::memcpy(memory.data() + 6, &second, 8);
        // base+16: E9 rel32 -> base+40
        memory[16] = 0xE9;
        const std::int32_t rel = 40 - (16 + 5);
        std::memcpy(memory.data() + 17, &rel, 4);
        // base+40: 48 B8 <0x180001234> FF E0
        memory[40] = 0x48; memory[41] = 0xB8;
        const std::uint64_t far = 0x180001234;
        std::memcpy(memory.data() + 42, &far, 8);
        memory[50] = 0xFF; memory[51] = 0xE0;
        check(FollowJumps(base, read) == 0x180001234, "follows an SKSE trampoline, a rel32 jump and a mov/jmp to the detour");
        check(FollowJumps(base, read, 1) == base + 16, "stops after a_hops jumps");
        memory[0] = 0x55;  // push rbp: real code
        check(FollowJumps(base, read) == base, "real code is where it stops");
        check(FollowJumps(0x1000, read) == 0x1000, "unreadable memory stops it");
    }
    return failures;
}

#include "features/menu/core/Pacer.h"

int RunPacerTests()
{
    using DovahMenu::Core::Pacer;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) { if (!ok) { ++failures; std::printf("FAIL pacer: %s\n", label); } };
    Pacer pacer;
    check(!pacer.Wanted(), "no ticks before any work starts");
    pacer.Wake();
    check(pacer.Wanted(), "work starting asks for ticks");
    auto begun = pacer.Begin();
    check(!pacer.Settle(true, begun) && pacer.Wanted(), "ticks continue while work is pending");
    begun = pacer.Begin();
    check(pacer.Settle(false, begun) && !pacer.Wanted(), "ticks stop once nothing is pending");
    pacer.Wake();
    begun = pacer.Begin();
    pacer.Wake();  // new work starts while a tick is running
    check(!pacer.Settle(false, begun) && pacer.Wanted(), "a wake during a tick is not lost");
    begun = pacer.Begin();
    check(pacer.Settle(false, begun) && !pacer.Wanted(), "and the next idle tick stops them");
    return failures;
}
