#pragma once
// The controller combo that opens the hub (LB+X, Back+Start or Back+Y), decided per input frame without the
// game, so it can be tested. The combo's first button is held while its second is pressed.
//
// Back belongs to the game unless it is held as the start of a Back combo: its press is held back until the
// combo's second button arrives (the hub toggles and the game never sees Back) or Back is released alone (the
// game is then handed one Back press that frame and its release the next, a tap on release).
//
// DHUB-253: LB is never held back, as DovahHub's own LB + A leaves it with the game: the gate only notes
// whether it is down. The game blocks or swings the left hand as it always does, and gets LB's release.
//
// That is all it ever keeps from the game: Back while it may still start a Back combo (handed back on
// release), and the second button once the combo fired, until it is released (and Back, for a Back combo).
// Every other button, stick and trigger passes untouched. Held buttons send an event every input frame, so a
// combo button that falls silent without a release (the release was lost to a load or a focus change) is
// forgotten after kQuietFrames frames and can never keep a later press from the game, nor make one a combo.

#include <cstdint>

namespace DovahMenu::Core::Pad
{
    // XInput button bits, as Skyrim's gamepad ButtonEvents carry them in their id code.
    inline constexpr std::uint32_t kStart = 0x0010;
    inline constexpr std::uint32_t kBack = 0x0020;
    inline constexpr std::uint32_t kLB = 0x0100;
    inline constexpr std::uint32_t kA = 0x1000;
    inline constexpr std::uint32_t kX = 0x4000;
    inline constexpr std::uint32_t kY = 0x8000;

    struct Press
    {
        std::uint32_t button = 0;
        bool pressed = false;  // value > 0
        bool down = false;     // the press edge (pressed, held for 0 s)
    };

    // Input frames a withheld combo button may go without an event before the gate forgets it.
    inline constexpr int kQuietFrames = 30;

    enum class Kept
    {
        None,      // passed to the game
        Withheld,  // Back that may still start the combo: the game gets it on release
        Combo,     // a button of the combo that fired: the game never sees it
    };

    struct Decision
    {
        bool swallow = false;    // keep this event from the game
        bool toggleHub = false;  // the combo completed on this event
        Kept kept = Kept::None;
    };

    enum class Replay
    {
        None,
        Down,  // hand the game a Back press this frame
        Up,    // hand the game the matching Back release this frame
    };

    class Gate
    {
    public:
        // Before a frame's events. a_eligible: the combo is on and the hub could open now. a_first: the button
        // held (kBack or kLB). a_second: the button pressed (kStart, kY or kX). a_firstDownThisFrame: the frame
        // carries a press edge of the first button, so a second button earlier in the same list still completes
        // the combo. a_firstHeldOnPad (DHUB-254): XInput, read straight from the pad, has the first button held, so
        // the second still makes the combo when another mod kept the first from the game (a DovahPad profile that
        // keeps LB). It is this frame's reading only, never remembered.
        void Begin(bool a_eligible, std::uint32_t a_first, std::uint32_t a_second, bool a_firstDownThisFrame, bool a_firstHeldOnPad = false)
        {
            m_firstOnPad = a_first != kBack && a_firstHeldOnPad;
            if (a_first != m_first || a_second != m_second) {
                Reset();  // the combo was changed: nothing held for the old one counts
            }
            m_eligible = a_eligible;
            m_first = a_first;
            m_second = a_second;
            m_comboThisFrame = false;
            if (Tracking() && ++m_quietFrames > kQuietFrames) {
                Reset();
                m_wentQuiet = true;
            }
            if (m_upNext) {
                m_upNext = false;
                m_replay = Replay::Up;
            }
            if (a_firstDownThisFrame) {
                if (m_first != kBack) {
                    m_firstHeld = true;
                } else if (a_eligible && !m_backForCombo) {
                    m_pending = true;
                }
            }
        }

        // A Back combo (Back+Start, Back+Y).
        void Begin(bool a_eligible, std::uint32_t a_second, bool a_backDownThisFrame)
        {
            Begin(a_eligible, kBack, a_second, a_backDownThisFrame);
        }

        Decision Feed(const Press& a_press)
        {
            if (a_press.button == m_first || a_press.button == m_second) {
                m_quietFrames = 0;
            }
            auto out = m_first == kBack ? DecideBack(a_press) : DecideHeld(a_press);
            if (out.swallow && out.kept == Kept::None) {
                out.kept = Kept::Combo;
            }
            return out;
        }

        // After a frame's events: what to hand the game in place of the withheld Back, if anything.
        Replay TakeReplay()
        {
            const auto replay = m_replay;
            m_replay = Replay::None;
            return replay;
        }

        // Something is being kept from the game, or will be until a release.
        bool Withholding() const { return m_pending || m_backForCombo || m_secondForCombo; }
        // Withholding, or LB noted as down (it isn't kept from the game, but a lost release must still be forgotten).
        bool Tracking() const { return Withholding() || m_firstHeld; }

        // True once after Begin forgot combo buttons that went quiet without a release.
        bool TakeWentQuiet()
        {
            const bool quiet = m_wentQuiet;
            m_wentQuiet = false;
            return quiet;
        }

        // The game lost focus, frames stopped for a while, or a save is loading: button releases may
        // have been missed, so forget what was held. A replayed Back press keeps its pending release.
        void Reset()
        {
            m_pending = false;
            m_backForCombo = false;
            m_secondForCombo = false;
            m_firstHeld = false;
            m_comboThisFrame = false;
            m_quietFrames = 0;
        }

    private:
        Decision DecideBack(const Press& a_press)
        {
            Decision out;
            if (a_press.button == kBack) {
                if (a_press.down) {
                    if (m_backForCombo && !m_comboThisFrame) {
                        // A new press while the last combo's Back was never seen released: that release
                        // was lost (the game lost focus). Treat this as a fresh press.
                        m_backForCombo = false;
                    }
                    if (m_backForCombo) {
                        out.swallow = true;  // the combo already took this press, earlier in the frame
                    } else if (m_eligible) {
                        m_pending = true;
                        out.swallow = true;
                        out.kept = Kept::Withheld;
                    }
                } else if (a_press.pressed) {
                    out.swallow = m_pending || m_backForCombo;
                    out.kept = m_pending ? Kept::Withheld : Kept::None;
                } else {
                    if (m_pending) {
                        m_pending = false;
                        m_replay = Replay::Down;  // Back was released alone: it was the game's
                        m_upNext = true;
                        out.swallow = true;
                        out.kept = Kept::Withheld;
                    } else if (m_backForCombo) {
                        m_backForCombo = false;
                        out.swallow = true;
                    }
                }
                return out;
            }
            if (a_press.button == m_second) {
                if (a_press.down && m_secondForCombo) {
                    m_secondForCombo = false;  // its release was lost; this is a new press
                }
                if (a_press.down && m_eligible && m_pending) {
                    m_pending = false;
                    m_backForCombo = true;  // Back stays with the combo until it is released
                    m_secondForCombo = true;
                    m_comboThisFrame = true;
                    out.toggleHub = true;
                    out.swallow = true;
                } else {
                    out = KeepSecond(a_press);
                }
            }
            return out;
        }

        // DHUB-253: LB+X. The first button is only noted, never kept; the second is the combo's once it fired.
        Decision DecideHeld(const Press& a_press)
        {
            Decision out;
            if (a_press.button == m_first) {
                m_firstHeld = a_press.pressed;
                return out;  // the game's, always: press, hold and release
            }
            if (a_press.button == m_second) {
                if (a_press.down && m_secondForCombo) {
                    m_secondForCombo = false;  // its release was lost; this is a new press
                }
                if (a_press.down && m_eligible && (m_firstHeld || m_firstOnPad)) {
                    m_secondForCombo = true;
                    m_comboThisFrame = true;
                    out.toggleHub = true;
                    out.swallow = true;
                } else {
                    out = KeepSecond(a_press);
                }
            }
            return out;
        }

        // The rest of the second button's press after the combo fired (held, then released) stays the combo's.
        Decision KeepSecond(const Press& a_press)
        {
            Decision out;
            if (m_secondForCombo) {
                out.swallow = true;
                if (!a_press.pressed) {
                    m_secondForCombo = false;
                }
            }
            return out;
        }

        bool m_eligible = false;
        std::uint32_t m_first = kBack;
        std::uint32_t m_second = kStart;
        bool m_pending = false;         // Back is down and its press is held back from the game
        bool m_backForCombo = false;    // Back started a combo that fired: its events stay hidden
        bool m_secondForCombo = false;  // the second button fired the combo: its events stay hidden
        bool m_firstHeld = false;       // LB is down (noted only: the game has it)
        bool m_firstOnPad = false;      // DHUB-254: XInput has LB down this frame, whatever the game's events say
        bool m_upNext = false;          // a replayed Back press still needs its release
        bool m_comboThisFrame = false;  // the combo fired during the current frame
        Replay m_replay = Replay::None;
        int m_quietFrames = 0;          // frames since a first- or second-button event while tracking
        bool m_wentQuiet = false;
    };
}
