// DHUB-254: a pad combo read from the game's events and from XInput (src/PadPress.h). Each press acts once, whichever
// reader sees it first or alone; XInput's reader fires once per hold, and never for a press held through a focus change.
#include "PadPress.h"

#include <cstdio>

int RunPadPressTests()
{
    using namespace DovahHub::PadPress;
    int failures = 0;
    const auto check = [&](bool ok, const char* label) {
        if (!ok) {
            ++failures;
            std::printf("FAIL pad press: %s\n", label);
        }
    };
    constexpr auto Game = Reader::Game;
    constexpr auto Pad = Reader::XInput;

    {
        Once once;
        check(once.Fire(Game, 1000), "the game's sighting acts");
        check(!once.Fire(Pad, 1040), "XInput's sighting of the same press does nothing");
        check(once.Fire(Game, 1300), "the game's next press acts");
        check(!once.Fire(Pad, 1330), "and XInput's sighting of it does nothing");
    }
    {
        Once once;
        check(once.Fire(Pad, 1000), "XInput first: its sighting acts");
        check(!once.Fire(Game, 1030), "the game's sighting of the same press does nothing");
    }
    {
        // The game never sees LB (another mod kept it): only XInput reads the presses, and each acts.
        Once once;
        check(once.Fire(Pad, 1000) && once.Fire(Pad, 1200) && once.Fire(Pad, 1250), "XInput alone: every press acts");
    }
    {
        // A pad that isn't XInput, or taps shorter than a poll: only the game reads them.
        Once once;
        check(once.Fire(Game, 1000) && once.Fire(Game, 1100), "the game alone: every press acts");
    }
    {
        // A tap XInput missed, then a second press XInput sees before the game does: the second still acts once.
        Once once;
        check(once.Fire(Game, 1000), "the tap acts");
        check(!once.Fire(Pad, 1150), "XInput's first sighting is taken as the tap's");
        check(once.Fire(Game, 1160), "the game's sighting of the second press acts");
    }
    {
        Once once;
        check(once.Fire(Game, 1000), "a press");
        check(once.Fire(Pad, 1000 + kSamePressMs), "the other reader past the window is a press of its own");
        check(!once.Fire(Game, 1000 + kSamePressMs + 10), "and the game's sighting of that one does nothing");
    }
    {
        Once once;
        once.Fire(Game, 1000);
        once.Reset();
        check(once.Fire(Pad, 1040), "after a load nothing carries over");
    }
    {
        // Each reader's sighting is matched once: after XInput matched the game's press, its own next press acts.
        Once once;
        once.Fire(Game, 1000);
        once.Fire(Pad, 1040);
        check(once.Fire(Pad, 1200), "XInput's next press acts");
        check(!once.Fire(Game, 1220), "and the game's sighting of it does nothing");
    }

    constexpr std::uint16_t LB = 0x0100, X = 0x4000, A = 0x1000, Y = 0x8000;
    {
        Edge edge;
        check(!edge.Step(true, 0, LB, X), "nothing held");
        check(!edge.Step(true, LB, LB, X), "LB down");
        check(edge.Step(true, LB | X, LB, X), "X pressed with LB held: the combo");
        check(!edge.Step(true, LB | X, LB, X), "held: once per hold");
        check(!edge.Step(true, LB, LB, X), "X up");
        check(edge.Step(true, LB | X, LB, X), "X again with LB still held: a new press");
        check(!edge.Step(true, LB | X | A, LB, X), "another button with the combo held does nothing");
    }
    {
        Edge edge;
        edge.Step(true, 0, LB, X);
        check(!edge.Step(true, X, LB, X), "X first");
        check(!edge.Step(true, X | LB, LB, X), "then LB: not the combo");
        edge.Step(true, 0, LB, X);
        check(edge.Step(true, LB | X, LB, X), "both in one poll: the combo");
    }
    {
        Edge edge;
        check(!edge.Step(true, LB | X, LB, X), "the first reading is only the start (a combo already held at start)");
        edge.Step(true, LB, LB, X);
        check(!edge.Step(false, LB | X, LB, X), "not live (the game isn't in front): no combo");
        check(!edge.Step(true, LB | X, LB, X), "a press held through the focus change doesn't count when it comes back");
        edge.Step(true, LB, LB, X);
        check(edge.Step(true, LB | X, LB, X), "a new press after it does");
    }
    {
        Edge edge;
        edge.Step(true, LB, 0, 0);
        check(!edge.Step(true, LB | X, 0, 0), "a combo that isn't watched never fires");
        edge.Step(true, LB, LB, LB);
        check(!edge.Step(true, LB | X, LB, LB), "nor one whose two buttons are the same");
        edge.Step(true, LB, LB, A);
        check(edge.Step(true, LB | A, LB, A), "DovahHub's LB + A");
        edge.Step(true, Y, Y, X);
        check(edge.Step(true, Y | X, Y, X), "any pair DovahHub's settings allow");
    }
    if (!failures) {
        std::printf("PASS pad press: one press acts once whichever reader sees it (the game's events, XInput, or one alone); "
                    "XInput fires once per hold and never for a press held through a focus change\n");
    }
    return failures;
}
