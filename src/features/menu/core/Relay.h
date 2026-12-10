#pragma once

#include "features/menu/core/Keys.h"
#include <algorithm>
#include <functional>

namespace DovahMenu::Core::Relay
{
    struct Backend
    {
        std::function<bool()> foreground;
        std::function<bool(std::uint32_t)> held;
        std::function<bool(std::uint32_t, bool)> send;
    };

    // Advance once per input interval. Each injected down is owned until its matching up succeeds.
    class Sequence
    {
    public:
        explicit Sequence(Backend a_backend) : m_backend(std::move(a_backend)) {}
        bool Start(const Keys::Chord& a_chord)
        {
            if (Busy() || a_chord.empty() || !m_backend.foreground() || m_backend.held(a_chord.key)) {
                return false;
            }
            for (auto left : {0x2Au, 0x1Du, 0x38u}) {
                const auto right = left == 0x2A ? 0x36u : left == 0x1D ? 0x9Du : 0xB8u;
                if ((m_backend.held(left) || m_backend.held(right)) &&
                    std::find(a_chord.modifiers.begin(), a_chord.modifiers.end(), left) == a_chord.modifiers.end() &&
                    std::find(a_chord.modifiers.begin(), a_chord.modifiers.end(), right) == a_chord.modifiers.end()) { return false; }
            }
            m_chord = a_chord;
            m_stage = 0;
            m_ok = true;
            return true;
        }
        bool Busy() const { return m_stage >= 0 || !m_owned.empty(); }
        bool Succeeded() const { return m_ok && !Busy(); }
        void Cancel() { m_ok = false; m_stage = -1; Release(); }
        void Tick()
        {
            if (m_stage < 0) { Release(); return; }
            if (!m_backend.foreground()) { Cancel(); return; }
            switch (m_stage++) {
            case 0:
                for (auto key : m_chord.modifiers) {
                    if (!m_backend.held(key) && !Down(key)) { Cancel(); return; }
                }
                break;
            case 1:
                if (!Down(m_chord.key)) { Cancel(); }
                break;
            case 2:
                if (!Up(m_chord.key)) { Cancel(); }
                break;
            default:
                m_stage = -1;
                Release();
                break;
            }
        }
    private:
        bool Down(std::uint32_t a_key)
        {
            if (!m_backend.foreground() || !m_backend.send(a_key, true)) { return false; }
            m_owned.push_back(a_key);
            return true;
        }
        bool Up(std::uint32_t a_key)
        {
            const auto it = std::find(m_owned.begin(), m_owned.end(), a_key);
            if (it == m_owned.end()) { return true; }
            if (!m_backend.send(a_key, false)) { m_ok = false; return false; }
            m_owned.erase(it);
            return true;
        }
        void Release()
        {
            for (auto i = m_owned.size(); i > 0; --i) { Up(m_owned[i - 1]); }
        }
        Backend m_backend;
        Keys::Chord m_chord;
        std::vector<std::uint32_t> m_owned;
        int m_stage = -1;
        bool m_ok = false;
    };

    // Before a relayed key is pressed: wait, one input interval at a time, until the game has its input back.
    // Picking a mod in DovahMenu closes Magelight's focus menu, and other mods hear that close a little later
    // (MiniPets keeps its overlay hidden, and drops its settings key, while any menu that pauses the game or
    // shows a cursor is open). The key goes once the menus have been clear for a_settle intervals in a row, or
    // after a_limit intervals whatever the menus say.
    class Settle
    {
    public:
        enum class Step
        {
            Waiting,
            Ready,     // clear for a_settle intervals
            TimedOut,  // a_limit intervals passed: press anyway
        };
        explicit Settle(int a_settle = 3, int a_limit = 60) : m_settle(a_settle), m_limit(a_limit) {}
        void Begin() { m_clear = 0; m_waited = 0; }
        Step Tick(bool a_menusClear)
        {
            ++m_waited;
            m_clear = a_menusClear ? m_clear + 1 : 0;
            if (m_clear >= m_settle) { return Step::Ready; }
            return m_waited >= m_limit ? Step::TimedOut : Step::Waiting;
        }
        int Waited() const { return m_waited; }
    private:
        int m_settle;
        int m_limit;
        int m_clear = 0;
        int m_waited = 0;
    };
}
