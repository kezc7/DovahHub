#include "pch.h"
#include "PadChords.h"
#include "GameThread.h"
#include "PadPress.h"
#include <Windows.h>
#include <Xinput.h>
#include <chrono>
#include <thread>

// DHUB-254: the pad combos read straight from XInput, the way DovahPad's safety switch reads Start + Back (DPAD-24), so a
// mod that keeps a combo's button from the game's events (a DovahPad profile that keeps LB) can't hide it.
namespace DovahHub::PadChords::XInput
{
    namespace
    {
        // A connected pad is read every step; while none is, the four slots are looked at every two seconds (a call for
        // an empty slot is slow).
        constexpr auto kStep = std::chrono::milliseconds(50);
        constexpr auto kScan = std::chrono::milliseconds(2000);

        std::atomic<Pressed> g_hub{ nullptr };
        std::atomic<Pressed> g_menu{ nullptr };
        std::atomic<std::uint16_t> g_held{ 0 };
        std::atomic<bool> g_started{ false };

        using GetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

        // As the page's gamepad feed loads it (hub/Gifts.inc): the game's own XInput, whichever version is there.
        GetState Load()
        {
            for (const wchar_t* name : { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" }) {
                if (auto* module = LoadLibraryW(name)) {
                    if (auto* fn = reinterpret_cast<GetState>(GetProcAddress(module, "XInputGetState"))) {
                        return fn;
                    }
                }
            }
            return nullptr;
        }

        // XInput reads the pad whatever window is in front; a combo counts only while the game is.
        bool GameInFront()
        {
            DWORD pid = 0;
            GetWindowThreadProcessId(GetForegroundWindow(), &pid);
            return pid == GetCurrentProcessId();
        }

        // Game work goes to the game thread through DovahHub's pump, never SKSE's queues (PUMP-RULE).
        void Hand(const std::atomic<Pressed>& a_who, std::uint64_t a_seenMs)
        {
            if (auto* pressed = a_who.load()) {
                DovahHub::GameThread::Defer([pressed, a_seenMs]() { pressed(a_seenMs); });
            }
        }

        void Poll(GetState a_get)
        {
            PadPress::Edge hub;
            PadPress::Edge menu;
            DWORD slot = 0;
            bool connected = false;
            auto nextScan = std::chrono::steady_clock::now();
            for (;;) {
                std::this_thread::sleep_for(kStep);
                const auto now = std::chrono::steady_clock::now();
                XINPUT_STATE state{};
                if (connected && a_get(slot, &state) != ERROR_SUCCESS) {
                    connected = false;
                    nextScan = now;
                    logger::info("DovahHub: the XInput pad in slot {} is gone; the pad combos come from the game's events only until one is back",
                                 slot + 1);
                }
                if (!connected && now >= nextScan) {
                    nextScan = now + kScan;
                    for (DWORD index = 0; index < XUSER_MAX_COUNT; ++index) {
                        if (a_get(index, &state) == ERROR_SUCCESS) {
                            slot = index;
                            connected = true;
                            logger::info("DovahHub: XInput pad in slot {}: the pad combos are read from it as well as from the game's events",
                                         slot + 1);
                            break;
                        }
                    }
                }
                const bool live = connected && GameInFront();
                const std::uint16_t buttons = live ? state.Gamepad.wButtons : 0;
                g_held = buttons;
                const auto chord = g_hubChord.load();
                if (hub.Step(live, buttons, static_cast<std::uint16_t>(chord >> 16), static_cast<std::uint16_t>(chord & 0xFFFF))) {
                    Hand(g_hub, NowMs());
                }
                const bool lbX = g_menuLbX.load();
                if (menu.Step(live, buttons, lbX ? 0x0100 : 0, lbX ? 0x4000 : 0)) {  // LB, X
                    Hand(g_menu, NowMs());
                }
            }
        }
    }

    void Watch(Chord a_chord, Pressed a_pressed)
    {
        (a_chord == Chord::Hub ? g_hub : g_menu) = a_pressed;
    }

    void Start()
    {
        if (g_started.exchange(true)) {
            return;
        }
        const auto get = Load();
        if (!get) {
            logger::warn("DovahHub: XInput unavailable; the pad combos come from the game's events only");
            return;
        }
        // For the whole session, as the page's gamepad feed: at quit Windows ends it, and nothing waits for it.
        std::thread([get]() { Poll(get); }).detach();
    }

    std::uint16_t Held() { return g_held.load(); }

    std::uint64_t NowMs()
    {
        return static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    }
}
