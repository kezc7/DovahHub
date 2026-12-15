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

    // DHUB-253: one input frame of LB+X, whose first button is LB. DHUB-254: a_lbOnPad is XInput's reading of LB for the
    // frame, which another mod can't hide.
    Frame RunLbXPad(Gate& a_gate, bool a_eligible, bool a_lbOnPad, std::vector<Press> a_presses)
    {
        Frame frame;
        bool lbDown = false;
        for (const auto& press : a_presses) {
            lbDown = lbDown || (press.button == kLB && press.down);
        }
        a_gate.Begin(a_eligible, kLB, kX, lbDown, a_lbOnPad);
        for (const auto& press : a_presses) {
            frame.decisions.push_back(a_gate.Feed(press));
        }
        frame.presses = std::move(a_presses);
        frame.replay = a_gate.TakeReplay();
        return frame;
    }

    Frame RunLbX(Gate& a_gate, bool a_eligible, std::vector<Press> a_presses) { return RunLbXPad(a_gate, a_eligible, false, std::move(a_presses)); }

    bool Passed(const Decision& a_decision) { return !a_decision.swallow && !a_decision.toggleHub && a_decision.kept == Kept::None; }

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

    // DHUB-253: LB+X. LB is the game's, always, as with DovahHub's own LB + A; only the X that completes the
    // combo (and the rest of that X press) is kept.
    {
        Gate gate;
        auto f = RunLbX(gate, true, { Down(kLB) });
        check(Passed(f.decisions[0]) && f.replay == Replay::None, "LB+X: an LB press reaches the game at once");
        f = RunLbX(gate, true, { Held(kLB) });
        check(Passed(f.decisions[0]), "LB+X: a held LB reaches the game");
        f = RunLbX(gate, true, { Up(kLB) });
        check(Passed(f.decisions[0]) && f.replay == Replay::None, "LB+X: LB released alone reaches the game, with nothing replayed");
        check(!gate.Withholding() && !gate.Tracking(), "LB+X: an LB tap leaves nothing behind");
    }
    {
        Gate gate;
        RunLbX(gate, true, { Down(kLB) });
        auto f = RunLbX(gate, true, { Held(kLB), Down(kX) });
        check(Passed(f.decisions[0]), "LB+X: LB stays the game's while the combo fires");
        check(f.decisions[1].toggleHub && f.decisions[1].swallow && f.decisions[1].kept == Kept::Combo, "LB+X: X held with LB completes the combo");
        f = RunLbX(gate, true, { Held(kLB), Held(kX) });
        check(Passed(f.decisions[0]) && f.decisions[1].swallow && !f.decisions[1].toggleHub, "LB+X: the combo's X stays hidden while held");
        f = RunLbX(gate, true, { Up(kX), Held(kLB) });
        check(f.decisions[0].swallow && Passed(f.decisions[1]), "LB+X: the combo's X release is kept, LB still passes");
        check(!gate.Withholding(), "LB+X: once X is up nothing is kept");
        f = RunLbX(gate, true, { Up(kLB) });
        check(Passed(f.decisions[0]) && f.replay == Replay::None && !gate.Tracking(), "LB+X: LB's release reaches the game");
    }
    {
        // X alone, and X pressed before LB: no combo, the game has X.
        Gate gate;
        auto f = RunLbX(gate, true, { Down(kX) });
        check(Passed(f.decisions[0]), "LB+X: X alone is the game's");
        f = RunLbX(gate, true, { Held(kX), Down(kLB) });
        check(Passed(f.decisions[0]) && Passed(f.decisions[1]), "LB+X: LB pressed while X is already held is no combo");
        f = RunLbX(gate, true, { Up(kX), Held(kLB) });
        check(Passed(f.decisions[0]) && Passed(f.decisions[1]), "LB+X: and X's release is the game's");
    }
    {
        // Both edges in one frame, X listed first.
        Gate gate;
        auto f = RunLbX(gate, true, { Down(kX), Down(kLB) });
        check(f.decisions[0].toggleHub && f.decisions[0].swallow && Passed(f.decisions[1]), "LB+X: simultaneous X and LB still make the combo");
    }
    {
        // LB held down: each X tap toggles (open, then close), and every LB event passes.
        Gate gate;
        RunLbX(gate, true, { Down(kLB) });
        auto f = RunLbX(gate, true, { Held(kLB), Down(kX) });
        check(f.decisions[1].toggleHub, "LB+X: the first X opens");
        RunLbX(gate, true, { Held(kLB), Up(kX) });
        f = RunLbX(gate, true, { Held(kLB), Down(kX) });
        check(Passed(f.decisions[0]) && f.decisions[1].toggleHub, "LB+X: a second X with LB still held closes");
    }
    {
        // The combo can't fire now (main menu, another menu, Off): LB and X are both the game's.
        Gate gate;
        RunLbX(gate, false, { Down(kLB) });
        auto f = RunLbX(gate, false, { Held(kLB), Down(kX) });
        check(Passed(f.decisions[0]) && Passed(f.decisions[1]), "LB+X: X with LB held passes when the combo is not available");
        f = RunLbX(gate, false, { Up(kX), Up(kLB) });
        check(Passed(f.decisions[0]) && Passed(f.decisions[1]) && !gate.Withholding(), "LB+X: and so do their releases");
    }
    {
        // While LB is held, every other button passes, Back and Start included: no Back is withheld under LB+X.
        Gate gate;
        RunLbX(gate, true, { Down(kLB) });
        for (const auto button : { 0x0001u, 0x0002u, kStart, kBack, 0x0040u, 0x0200u, kA, 0x2000u, kY, 0x0009u, 0x000Au }) {
            for (const auto& press : { Down(button), Held(button), Up(button) }) {
                const auto f = RunLbX(gate, true, { Held(kLB), press });
                check(Passed(f.decisions[1]) && f.replay == Replay::None, "LB+X: other buttons reach the game while LB is held");
            }
        }
    }
    {
        // LB's release lost to a focus change: the hook resets the gate, and a later X alone is the game's.
        Gate gate;
        RunLbX(gate, true, { Down(kLB) });
        gate.Reset();
        auto f = RunLbX(gate, true, { Down(kX) });
        check(Passed(f.decisions[0]), "LB+X: X after a reset that forgot LB is the game's");
    }
    {
        // LB's release lost with no reset: after kQuietFrames frames without an LB event, LB is forgotten.
        Gate gate;
        RunLbX(gate, true, { Down(kLB) });
        for (int i = 0; i < kQuietFrames; ++i) {
            RunLbX(gate, true, {});
        }
        check(gate.Tracking() && !gate.TakeWentQuiet(), "LB+X: a short silence keeps LB noted");
        RunLbX(gate, true, {});
        check(!gate.Tracking() && gate.TakeWentQuiet() && !gate.TakeWentQuiet(), "LB+X: silence past kQuietFrames forgets LB, reported once");
        auto f = RunLbX(gate, true, { Down(kX) });
        check(Passed(f.decisions[0]), "LB+X: a later X alone is not made a combo by a lost LB release");
    }
    {
        // A long LB hold repeats every frame, so it is never taken for silence.
        Gate gate;
        RunLbX(gate, true, { Down(kLB) });
        for (int i = 0; i < kQuietFrames * 4; ++i) {
            RunLbX(gate, true, { Held(kLB) });
        }
        auto f = RunLbX(gate, true, { Held(kLB), Down(kX) });
        check(f.decisions[1].toggleHub, "LB+X: X after a long LB hold still makes the combo");
    }
    {
        // The combo's X release lost (a load), then LB released: a fresh X press later is the game's, and the
        // gate says it forgot the X it was keeping once it went quiet.
        Gate gate;
        RunLbX(gate, true, { Down(kLB) });
        RunLbX(gate, true, { Held(kLB), Down(kX) });
        RunLbX(gate, true, { Up(kLB) });
        check(gate.Withholding(), "LB+X: the fired X is still kept until its release");
        auto f = RunLbX(gate, true, { Down(kX) });
        check(Passed(f.decisions[0]), "LB+X: a new X press after a lost X release reaches the game");
        f = RunLbX(gate, true, { Up(kX) });
        check(Passed(f.decisions[0]) && !gate.Withholding(), "LB+X: and so does its release");

        Gate quiet;
        RunLbX(quiet, true, { Down(kLB) });
        RunLbX(quiet, true, { Held(kLB), Down(kX) });
        for (int i = 0; i <= kQuietFrames; ++i) {
            RunLbX(quiet, true, {});
        }
        check(!quiet.Withholding() && quiet.TakeWentQuiet(), "LB+X: a fired X that goes quiet is forgotten");
        f = RunLbX(quiet, true, { Held(kX) });
        check(Passed(f.decisions[0]), "LB+X: held X events after that reach the game");
    }
    {
        // DHUB-254: the game never saw LB, because another mod kept it (a DovahPad profile that keeps LB); XInput has it.
        Gate gate;
        auto f = RunLbXPad(gate, true, true, {});
        check(!gate.Tracking() && !gate.Withholding(), "LB+X: LB held on the pad alone leaves nothing to forget");
        f = RunLbXPad(gate, true, true, { Down(kX) });
        check(f.decisions[0].toggleHub && f.decisions[0].swallow && f.decisions[0].kept == Kept::Combo,
              "LB+X: X pressed with LB held only on the pad completes the combo, and X is kept");
        f = RunLbXPad(gate, true, true, { Held(kX) });
        check(f.decisions[0].swallow && !f.decisions[0].toggleHub, "LB+X: that X stays hidden while held, without firing again");
        f = RunLbXPad(gate, true, false, { Up(kX) });
        check(f.decisions[0].swallow && !gate.Withholding(), "LB+X: its release is kept too, after LB was let go on the pad");
        f = RunLbXPad(gate, true, false, { Down(kX) });
        check(Passed(f.decisions[0]), "LB+X: X with LB held neither in the game nor on the pad reaches the game");
        RunLbXPad(gate, true, false, { Up(kX) });
        f = RunLbXPad(gate, false, true, { Down(kX) });
        check(Passed(f.decisions[0]), "LB+X: not eligible, LB on the pad changes nothing");
        RunLbXPad(gate, false, true, { Up(kX) });
        RunLbXPad(gate, true, true, {});
        f = RunLbXPad(gate, true, false, { Down(kX) });
        check(Passed(f.decisions[0]), "LB+X: the pad's LB is that frame's reading, never remembered");
        RunLbXPad(gate, true, false, { Up(kX) });
        // Both readers have LB: one combo, as before.
        RunLbXPad(gate, true, true, { Down(kLB) });
        f = RunLbXPad(gate, true, true, { Held(kLB), Down(kX) });
        check(Passed(f.decisions[0]) && f.decisions[1].toggleHub && f.decisions[1].swallow, "LB+X: LB in the game and on the pad fires once");
        RunLbXPad(gate, true, true, { Held(kLB), Up(kX) });
        RunLbXPad(gate, true, false, { Up(kLB) });
        check(!gate.Withholding() && !gate.Tracking(), "LB+X: and leaves nothing behind");
        // A Back combo reads Back from the game only: Back is held back from it, so the pad's reading can't stand in.
        Gate back;
        back.Begin(true, kBack, kStart, false, true);
        check(Passed(back.Feed(Down(kStart))) && !back.Withholding(), "Back+Start: a pad reading of the first button is ignored");
    }
    {
        // The combo changed in the page while Back was held for Back+Start: nothing held for the old combo counts.
        Gate gate;
        Run(gate, true, kStart, { Down(kBack) });
        check(gate.Withholding(), "Back+Start: Back is withheld");
        auto f = RunLbX(gate, true, { Held(kBack) });
        check(Passed(f.decisions[0]) && !gate.Withholding(), "a change to LB+X forgets the withheld Back");
        f = RunLbX(gate, true, { Up(kBack) });
        check(Passed(f.decisions[0]) && f.replay == Replay::None, "and Back's release is the game's");
        // And back again: LB noted under LB+X doesn't carry into Back+Start.
        RunLbX(gate, true, { Down(kLB) });
        Run(gate, true, kStart, { Held(kLB) });
        check(!gate.Tracking(), "a change to Back+Start forgets LB");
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
