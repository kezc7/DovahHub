#include "Input.h"
#include "GameThread.h"
#include "Hub.h"
#include "Launcher.h"
#include "PadChords.h"
#include "SelfTest.h"
#include "Settings.h"
#include "features/menu/core/HookSite.h"
#include "features/menu/core/Pacer.h"
#include "features/menu/core/PadGate.h"
#include "features/menu/core/Relay.h"
#include <Windows.h>
#include <Xinput.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stop_token>
#include <thread>

namespace DovahMenu::Input
{
    bool GameIsForeground()
    {
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        return pid == GetCurrentProcessId();
    }
    namespace
    {
        bool Held(std::uint32_t key)
        {
            const auto scan = key >= 0x80 ? (0xE000 | (key - 0x80)) : key;
            const auto vk = MapVirtualKeyW(scan, MAPVK_VSC_TO_VK_EX);
            return vk && (GetAsyncKeyState(static_cast<int>(vk)) & 0x8000) != 0;
        }
        bool Send(std::uint32_t key, bool down)
        {
            if (!key || key > 0xFF || (down && !GameIsForeground())) { return false; }
            INPUT input{};
            input.type = INPUT_KEYBOARD;
            input.ki.wScan = static_cast<WORD>(key >= 0x80 ? key - 0x80 : key);
            input.ki.dwFlags = KEYEVENTF_SCANCODE | (key >= 0x80 ? KEYEVENTF_EXTENDEDKEY : 0) | (down ? 0 : KEYEVENTF_KEYUP);
            return SendInput(1, &input, sizeof(input)) == 1;
        }
        Core::Relay::Sequence g_sequence{ { &GameIsForeground, &Held, &Send } };
        Done g_done;
        // A relay waits for the game to have its input back before the key goes (DMN-28).
        std::optional<Core::Keys::Chord> g_waiting;
        Core::Relay::Settle g_settle;

        std::atomic<bool> g_posted{false};
        // DMN-46: the tick thread lives as long as the game. At quit Windows ends it before static destructors
        // run, so a std::jthread destructor would only stop and join a thread that is gone, through a stop
        // callback on condition variables already destroyed. It is made once and never destroyed.
        std::thread* g_clock = nullptr;
        // The 25 ms tick runs only while something is pending (Core::Pacer); otherwise the thread sleeps.
        Core::Pacer g_pacer;
        std::mutex g_sleepMutex;
        std::condition_variable_any g_sleep;
        bool g_loggedIdle = false;
        using Dispatch = void(RE::BSTEventSource<RE::InputEvent*>*, RE::InputEvent**);
        REL::Relocation<Dispatch> g_dispatch;
        bool g_controllerAvailable = false;

        // DMN-35: a press of another mod's hotkey. Settle: wait until nothing is in front of the game; Down: the
        // next input frame carries the key-down; Up: the one after carries the key-up.
        struct GameKey
        {
            enum class Step { Settle, Down, Up };
            std::uint32_t code = 0;
            Step step = Step::Settle;
            KeyDone done;
        };
        std::optional<GameKey> g_gameKey;
        Core::Relay::Settle g_keySettle;
        RE::ButtonEvent* g_keyboardEvent = nullptr;  // reused, as the Back replay is
        RE::ButtonEvent* g_mouseEvent = nullptr;

        // The event a frame of the press adds to the list, or nullptr when there's none this frame.
        RE::InputEvent* GameKeyEvent()
        {
            if (!g_gameKey || g_gameKey->step == GameKey::Step::Settle) {
                return nullptr;
            }
            const bool mouse = g_gameKey->code >= 256;
            auto*& event = mouse ? g_mouseEvent : g_keyboardEvent;
            const auto id = mouse ? g_gameKey->code - 256 : g_gameKey->code;
            if (!event) {
                event = RE::ButtonEvent::Create(mouse ? RE::INPUT_DEVICE::kMouse : RE::INPUT_DEVICE::kKeyboard, RE::BSFixedString(""), id, 0.0f, 0.0f);
                if (!event) {
                    auto done = std::move(g_gameKey->done);
                    g_gameKey.reset();
                    GameThread::Queue("a hotkey press", [done = std::move(done)]() { done(false, "the game could not make a key event"); });
                    return nullptr;
                }
            }
            const bool down = g_gameKey->step == GameKey::Step::Down;
            event->idCode = id;
            event->GetRuntimeData().value = down ? 1.0f : 0.0f;
            event->GetRuntimeData().heldDownSecs = down ? 0.0f : 0.1f;
            event->next = nullptr;
            if (down) {
                g_gameKey->step = GameKey::Step::Up;
            } else {
                auto done = std::move(g_gameKey->done);
                const auto code = g_gameKey->code;
                g_gameKey.reset();
                GameThread::Queue("a hotkey press", [done = std::move(done), code]() { done(true, std::format("key-down and key-up of code {} went to the game", code)); });
            }
            return event;
        }

        // DMN-35: the self-test's listener on the game's input dispatcher.
        class KeyWatch final : public RE::BSTEventSink<RE::InputEvent*>
        {
        public:
            std::uint32_t code = 0;
            std::function<void(std::string)> seen;
            bool added = false;

            RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events, RE::BSTEventSource<RE::InputEvent*>*) override
            {
                if (!seen) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                for (auto* event = a_events ? *a_events : nullptr; event; event = event->next) {
                    const auto* button = event->AsButtonEvent();
                    if (!button || !button->IsDown()) {
                        continue;
                    }
                    const bool mouse = button->GetDevice() == RE::INPUT_DEVICE::kMouse;
                    if ((button->GetDevice() == RE::INPUT_DEVICE::kKeyboard || mouse) && button->GetIDCode() + (mouse ? 256u : 0u) == code) {
                        auto callback = std::move(seen);
                        seen = {};
                        auto inFront = MenuInFront();
                        GameThread::Queue("a watched key", [callback = std::move(callback), inFront = std::move(inFront)]() { callback(inFront); });
                        break;
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        KeyWatch g_keyWatch;
        // Back belongs to the game unless it starts a Back opening combo (Core::Pad::Gate); LB, for LB+X, always
        // does. A Back press that turned out not to start one is handed to the game on release, through this one
        // reused event.
        Core::Pad::Gate g_pad;
        // DHUB-254: one press of the combo, whether the game's events or XInput saw it first (PadPress.h).
        DovahHub::PadPress::Once g_once;
        RE::ButtonEvent* g_backReplay = nullptr;
        RE::BSFixedString g_backUserEvent;
        float g_backHeldSecs = 0.1f;

        // After a load: report the first controller press, with what the game's control map does with
        // it, so a log can tell a pad the game ignores from one that never reached the game.
        const char* g_firstPressAfter = nullptr;
        std::uintptr_t g_callSite = 0;
        std::uintptr_t g_ourTarget = 0;
        std::uintptr_t g_innerTarget = 0;
        bool g_chainLogged = false;

        const char* PadName(std::uint32_t a_code)
        {
            switch (a_code) {
            case 0x0001: return "Up"; case 0x0002: return "Down"; case 0x0004: return "Left"; case 0x0008: return "Right";
            case 0x0010: return "Start"; case 0x0020: return "Back"; case 0x0040: return "LS"; case 0x0080: return "RS";
            case 0x0100: return "LB"; case 0x0200: return "RB"; case 0x1000: return "A"; case 0x2000: return "B";
            case 0x4000: return "X"; case 0x8000: return "Y"; case 0x0009: return "LT"; case 0x000A: return "RT";
            default: return "button";
            }
        }


        // The DLL (or "the game") a code address belongs to, after the jumps in front of a detour.
        std::string ModuleOf(std::uintptr_t a_address)
        {
            const auto read = [](std::uintptr_t a_at, std::size_t a_count) -> const std::uint8_t* {
                MEMORY_BASIC_INFORMATION info{};
                if (!VirtualQuery(reinterpret_cast<const void*>(a_at), &info, sizeof(info)) || info.State != MEM_COMMIT ||
                    (info.Protect & (PAGE_NOACCESS | PAGE_GUARD)) ||
                    a_at + a_count > reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize) {
                    return nullptr;
                }
                return reinterpret_cast<const std::uint8_t*>(a_at);
            };
            const auto code = Core::Hook::FollowJumps(a_address, read);
            HMODULE module = nullptr;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                    reinterpret_cast<LPCWSTR>(code), &module) || !module) {
                return std::format("unknown code at {:X}", code);
            }
            if (reinterpret_cast<std::uintptr_t>(module) == REL::Module::get().base()) { return "the game"; }
            wchar_t path[MAX_PATH]{};
            const auto length = GetModuleFileNameW(module, path, MAX_PATH);
            return std::filesystem::path(std::wstring(path, length)).filename().string();
        }

        // Who sits before and after DovahMenu on the input call. Plugins that hook it later than DovahMenu
        // (at kDataLoaded after it) are only known once loading is over, so this runs at the first load.
        void LogChain()
        {
            if (g_chainLogged || !g_callSite || !g_ourTarget) { return; }
            g_chainLogged = true;
            const auto now = Core::Hook::CallTarget(g_callSite, reinterpret_cast<const std::uint8_t*>(g_callSite));
            const auto outer = now == g_ourTarget ? std::string("the game's poll") : ModuleOf(now) + " (hooked after DovahMenu)";
            logger::info("DovahMenu: input dispatch chain: {} -> DovahMenu -> {}", outer, g_innerTarget ? ModuleOf(g_innerTarget) : "the game");
        }

        RE::InputEvent* BackReplay(Core::Pad::Replay a_replay)
        {
            if (a_replay == Core::Pad::Replay::None) { return nullptr; }
            const bool down = a_replay == Core::Pad::Replay::Down;
            if (!g_backReplay) {
                g_backReplay = RE::ButtonEvent::Create(RE::INPUT_DEVICE::kGamepad, g_backUserEvent, Core::Pad::kBack, 0.0f, 0.0f);
                if (!g_backReplay) { logger::warn("DovahMenu: could not create the Back replay event; a Back tap was lost"); return nullptr; }
            }
            g_backReplay->SetUserEvent(g_backUserEvent);
            g_backReplay->GetRuntimeData().value = down ? 1.0f : 0.0f;
            g_backReplay->GetRuntimeData().heldDownSecs = down ? 0.0f : (std::max)(g_backHeldSecs, 0.01f);
            g_backReplay->next = nullptr;
            return g_backReplay;
        }

        // The combo is on and the hub could open or close now. Game thread.
        bool ComboEligible(const std::string& a_combo)
        {
            auto* ui = RE::UI::GetSingleton();
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return Hub::Available() && a_combo != "Off" && GameIsForeground() && player && player->Is3DLoaded() && ui &&
                !ui->IsMenuOpen(RE::MainMenu::MENU_NAME) && !ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME);
        }

        void ToggleHub(const std::string& a_combo, const char* a_how)
        {
            logger::info("DovahMenu: controller combo {} {} the hub{}", a_combo, Hub::IsOpen() ? "closes" : "opens", a_how);
            if (Hub::IsOpen()) { Hub::Close(); } else { Hub::Open(); }
        }

        // DHUB-254: XInput saw LB + X pressed. The game's events may not have carried it (a DovahPad profile that keeps
        // LB keeps it from the game); when they did, g_once makes the two one press. On the game thread, through the pump.
        void ComboReadFromPad(std::uint64_t a_seenMs)
        {
            const auto now = DovahHub::PadChords::XInput::NowMs();
            const auto& combo = Settings::Get().controllerCombo;
            if (now - a_seenMs > DovahHub::PadPress::kStaleMs) {
                logger::info("DovahMenu: controller combo read from the pad {} ms ago, after a stall; nothing done", now - a_seenMs);
                return;
            }
            if (combo != "LB+X" || !ComboEligible(combo) || !g_once.Fire(DovahHub::PadPress::Reader::XInput, now)) {
                return;
            }
            ToggleHub(combo, " (read from the pad; the game's events didn't carry it first)");
        }

        void DispatchInput(RE::BSTEventSource<RE::InputEvent*>* source, RE::InputEvent** events)
        {
            // Releases that happen while the game is not reading the pad never arrive. Without focus, or after
            // a long gap between input frames (alt-tab, a stall), forget what the combo was holding.
            static auto lastFrame = std::chrono::steady_clock::now();
            const auto now = std::chrono::steady_clock::now();
            if (!GameIsForeground() || now - lastFrame > std::chrono::milliseconds(500)) {
                if (g_pad.Withholding()) { logger::info("DovahMenu: controller combo state cleared after focus loss or an input gap"); }
                g_pad.Reset();
            }
            if (g_pad.TakeWentQuiet()) {
                logger::info("DovahMenu: controller combo state cleared: its buttons went quiet without a release");
            }
            lastFrame = now;
            const auto& combo = Settings::Get().controllerCombo;
            // DHUB-253: LB+X (the default), Back+Start or Back+Y; Off never gets this far as eligible.
            const auto first = combo == "LB+X" ? Core::Pad::kLB : Core::Pad::kBack;
            const auto second = combo == "LB+X" ? Core::Pad::kX : combo == "Back+Y" ? Core::Pad::kY : Core::Pad::kStart;
            const bool eligible = ComboEligible(combo);
            // A press of the first button anywhere in this frame counts, so a second button listed before it still
            // makes the combo.
            bool firstDown = false;
            for (auto* event = events ? *events : nullptr; event; event = event->next) {
                const auto* button = event->AsButtonEvent();
                if (button && button->GetDevice() == RE::INPUT_DEVICE::kGamepad && button->GetIDCode() == first && button->IsDown()) {
                    firstDown = true;
                }
                if (button && button->GetDevice() == RE::INPUT_DEVICE::kGamepad && button->GetIDCode() == Core::Pad::kBack && button->IsDown()) {
                    g_backUserEvent = button->QUserEvent();  // what the game's control map calls Back
                }
            }
            // DHUB-254: XInput holding LB counts too, so the X is still the combo's (and kept) when another mod kept LB.
            const bool firstOnPad = first == Core::Pad::kLB && (DovahHub::PadChords::XInput::Held() & Core::Pad::kLB) != 0;
            g_pad.Begin(eligible, first, second, firstDown, firstOnPad);
            struct Link { RE::InputEvent* event; RE::InputEvent* next; };
            std::vector<Link> links;
            RE::InputEvent* filtered = nullptr;
            auto** tail = &filtered;
            for (auto* event = events ? *events : nullptr; event;) {
                auto* next = event->next;
                bool swallow = false;
                // Which device was used last: the page shows its prompts (Enter / Esc, or A / B). DMN-45: a mouse
                // button counts as keyboard and mouse.
                if (const auto* pressed = event->AsButtonEvent(); pressed && pressed->IsDown() &&
                    (pressed->GetDevice() == RE::INPUT_DEVICE::kGamepad || pressed->GetDevice() == RE::INPUT_DEVICE::kKeyboard ||
                     pressed->GetDevice() == RE::INPUT_DEVICE::kMouse)) {
                    Hub::NoteInput(pressed->GetDevice() == RE::INPUT_DEVICE::kGamepad);
                }
                if (const auto* button = event->AsButtonEvent(); button && button->GetDevice() == RE::INPUT_DEVICE::kGamepad) {
                    const auto key = button->GetIDCode();
                    const auto decision = g_pad.Feed({ key, button->IsPressed(), button->IsDown() });
                    bool acted = false;
                    if (decision.toggleHub) {
                        acted = g_once.Fire(DovahHub::PadPress::Reader::Game, DovahHub::PadChords::XInput::NowMs());
                        if (acted) {
                            ToggleHub(combo, "");
                        } else {
                            logger::info("DovahMenu: controller combo {}: XInput had this press already; its X is still kept", combo);
                        }
                    }
                    if (key == Core::Pad::kBack && !button->IsPressed()) { g_backHeldSecs = button->HeldDuration(); }
                    swallow = decision.swallow;
                    // Only the combo's own buttons are ever kept, and only once it fired; say so whenever that
                    // happens with no DovahMenu view open (edges only: a held button repeats every frame).
                    if (decision.kept == Core::Pad::Kept::Combo && !Hub::IsOpen() && (button->IsDown() || !button->IsPressed())) {
                        logger::info("DovahMenu: controller {} {} kept from the game: part of the {} combo ({}; no DovahMenu view open)",
                                     PadName(key), button->IsDown() ? "press" : "release", combo,
                                     acted ? "it opens the hub now" : "the combo already fired");
                    }
                    if (g_firstPressAfter && button->IsDown()) {
                        logger::info("DovahMenu: first controller press after {}: {} (user event \"{}\"), {} by DovahMenu",
                                     g_firstPressAfter, PadName(key), button->QUserEvent().c_str(), swallow ? "withheld" : "passed on");
                        g_firstPressAfter = nullptr;
                    }
                }
                if (!swallow) { links.push_back({event,next}); *tail = event; tail = &event->next; }
                event = next;
            }
            const auto replay = g_pad.TakeReplay();
            if (auto* back = BackReplay(replay)) {
                *tail = back; tail = &back->next;
                if (replay == Core::Pad::Replay::Down) { logger::info("DovahMenu: Back handed to the game on release (no combo followed)"); }
            }
            // DMN-35: a hotkey DovahMenu is pressing for the player, at the end of this frame's list.
            if (auto* key = GameKeyEvent()) {
                *tail = key; tail = &key->next;
            }
            *tail = nullptr;
            g_dispatch(source, (events || filtered) ? &filtered : nullptr);
            for (const auto& link : links) { link.event->next = link.next; }
            if (g_backReplay) { g_backReplay->next = nullptr; }
            if (g_keyboardEvent) { g_keyboardEvent->next = nullptr; }
            if (g_mouseEvent) { g_mouseEvent->next = nullptr; }
        }

    }
    // No open menu that pauses the game or shows a cursor, apart from the HUD and the cursor itself: what
    // other mods (MiniPets among them) take as "nothing is in front of the game". Game thread.
    std::string MenuInFront(std::string_view a_except)
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) {
            return "the UI";
        }
        for (const auto& [name, entry] : ui->menuMap) {
            const auto* menu = entry.menu.get();
            if (!menu || (!menu->PausesGame() && !menu->UsesCursor())) {
                continue;
            }
            const std::string_view menuName = name.c_str();
            if (menuName == "HUD Menu" || menuName == "Cursor Menu" || (!a_except.empty() && menuName == a_except)) {
                continue;
            }
            if (ui->IsMenuOpen(name)) {
                return std::string(menuName);
            }
        }
        return {};
    }
    std::vector<std::string> OpenMenus()
    {
        std::vector<std::string> open;
        auto* ui = RE::UI::GetSingleton();
        if (!ui) {
            return open;
        }
        for (const auto& [name, entry] : ui->menuMap) {
            if (entry.menu && ui->IsMenuOpen(name)) {
                open.emplace_back(name.c_str());
            }
        }
        return open;
    }

    void HideMenu(std::string_view a_menu)
    {
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            queue->AddMessage(RE::BSFixedString(std::string(a_menu).c_str()), RE::UI_MESSAGE_TYPE::kHide, nullptr);
        }
    }

    void GameLoading(const char* a_why, bool a_loaded)
    {
        // One line per load: the reset when the save has loaded (or a new game began), and the one as it
        // starts loading only when something was actually held.
        if (a_loaded || g_pad.Withholding()) {
            logger::info("DovahMenu: controller combo state reset for {} ({})", a_why,
                         g_pad.Withholding() ? "it was holding a combo button" : "nothing was held");
        }
        g_pad.Reset();
        g_once.Reset();
        if (a_loaded) {
            g_firstPressAfter = a_why;
            LogChain();
        }
    }
    void SendChord(const Core::Keys::Chord& a_chord, Done a_done)
    {
        if (!Core::RelayAllowed(a_chord, Settings::Get().hotkey) || g_sequence.Busy() || g_waiting || g_done) { a_done(false); return; }
        g_waiting = a_chord;
        g_done = std::move(a_done);
        g_settle.Begin();
        Wake();
    }
    bool PressKey(std::uint32_t a_scancode, Done a_done)
    {
        if (g_sequence.Busy() || g_waiting || g_done || !g_sequence.Start(Core::Keys::Chord{ {}, a_scancode })) {
            return false;
        }
        g_done = std::move(a_done);
        Wake();
        return true;
    }
    bool PadHeld() { return g_pad.Withholding(); }
    void Wake()
    {
        {
            // Under the sleep mutex, so the thread cannot check for work and then sleep through this wake.
            const std::lock_guard lock{ g_sleepMutex };
            g_pacer.Wake();
        }
        g_sleep.notify_one();
    }
    bool PressGameKey(std::uint32_t a_code, KeyDone a_done)
    {
        if (!g_controllerAvailable || g_gameKey || a_code == 0 || a_code > 263) {
            return false;
        }
        g_gameKey = GameKey{ a_code, GameKey::Step::Settle, std::move(a_done) };
        g_keySettle.Begin();
        Wake();
        return true;
    }

    bool GameKeyBusy() { return g_gameKey.has_value(); }

    void WatchKey(std::uint32_t a_code, std::function<void(std::string)> a_seen)
    {
        auto* devices = RE::BSInputDeviceManager::GetSingleton();
        g_keyWatch.code = a_code;
        g_keyWatch.seen = std::move(a_seen);
        if (devices && g_keyWatch.seen && !g_keyWatch.added) {
            devices->AddEventSink(&g_keyWatch);
            g_keyWatch.added = true;
        }
    }

    void Tick()
    {
        // DMN-35: a hotkey press waits for the game to have its input back (DovahMenu, and Magelight's focus
        // menu after it, gone), as a relay does; the input frames then carry it (DispatchInput).
        if (g_gameKey && g_gameKey->step == GameKey::Step::Settle) {
            const auto inFront = MenuInFront();
            const auto step = g_keySettle.Tick(inFront.empty());
            if (step == Core::Relay::Settle::Step::TimedOut) {
                auto done = std::move(g_gameKey->done);
                g_gameKey.reset();
                done(false, inFront + " stayed in front of the game, so the key wasn't pressed");
            } else if (step != Core::Relay::Settle::Step::Waiting) {
                logger::info("DovahMenu: the game has its input back ({} input intervals); the key goes with the next input frames", g_keySettle.Waited());
                g_gameKey->step = GameKey::Step::Down;
            }
        }
        if (g_waiting) {
            const auto inFront = MenuInFront();
            const auto step = g_settle.Tick(inFront.empty());
            if (step == Core::Relay::Settle::Step::Waiting) { return; }
            const auto chord = *g_waiting;
            g_waiting.reset();
            if (step == Core::Relay::Settle::Step::TimedOut) {
                logger::warn("DovahMenu: {} is still open after {} input intervals; pressing {} anyway", inFront, g_settle.Waited(),
                             Core::Keys::ChordName(chord));
            } else {
                logger::info("DovahMenu: pressing {} once the game had its input back ({} input intervals)", Core::Keys::ChordName(chord),
                             g_settle.Waited());
            }
            if (!g_sequence.Start(chord)) {
                auto done = std::move(g_done); g_done = {};
                done(false);
            }
            return;
        }
        if (g_sequence.Busy()) { g_sequence.Tick(); }
        if (g_done && !g_sequence.Busy()) {
            auto done = std::move(g_done); g_done = {};
            done(g_sequence.Succeeded());
        }
    }
    void Init()
    {
        if (g_clock) { return; }
        // BSInputDeviceManager::PollInputDevices (67315 SE, 68617 AE) sends its event list with the call at +0x7B,
        // the same site DovahWheel, Wheeler and MeridianUI hook. On AE the call's target must be the input
        // dispatch (68655), unless another plugin's detour already sits there; SE has no target ID here, so only
        // the call itself is checked.
        REL::Relocation<std::uintptr_t> poll{RELOCATION_ID(67315, 68617)};
        const auto call = poll.address() + 0x7B;
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(call);
        const auto imageBegin = REL::Module::get().base();
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(imageBegin);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(imageBegin + static_cast<std::uintptr_t>(dos->e_lfanew));
        const auto imageEnd = imageBegin + nt->OptionalHeader.SizeOfImage;
        const std::uintptr_t expected = REL::Module::IsAE() ? REL::ID(68655).address() : 0;
        const auto site = Core::Hook::Classify(call, bytes, imageBegin, imageEnd, expected);
        logger::info("DovahMenu: input dispatch call at +{:X} (game {}): {}", call - imageBegin, REL::Module::get().version().string("."), Core::Hook::Name(site));
        if (Core::Hook::Installable(site)) {
            g_innerTarget = Core::Hook::CallTarget(call, bytes);
            if (site == Core::Hook::Site::Chained) {
                logger::info("DovahMenu: the call already goes to {}", ModuleOf(g_innerTarget));
            } else {
                g_innerTarget = 0;  // straight into the game
            }
            // DHUB-214: a trampoline of its own from SKSE's branch pool. SKSE::GetTrampoline() is DovahHub's, shared with
            // its lock tracer (FreezeProbes.cpp); allocating it again would replace that one's buffer.
            static auto* trampoline = new SKSE::Trampoline("DovahHub menu input");
            if (const auto* pool = SKSE::GetTrampolineInterface(); void* memory = pool ? pool->AllocateFromBranchPool(32) : nullptr) {
                trampoline->set_trampoline(memory, 32);
            } else {
                trampoline->create(32);
            }
            g_dispatch = trampoline->write_call<5>(call, DispatchInput);
            g_callSite = call;
            g_ourTarget = Core::Hook::CallTarget(call, bytes);  // the bytes now hold DovahMenu's own call
            g_controllerAvailable = true;
            // DHUB-254: LB + X read straight from the pad as well (DovahHub's poll, PadChords.cpp).
            DovahHub::PadChords::XInput::Watch(DovahHub::PadChords::XInput::Chord::Menu, &ComboReadFromPad);
            DovahHub::PadChords::XInput::Start();
        } else {
            logger::warn("DovahMenu: the input dispatch call is not where this build expects it ({}); controller opening disabled", Core::Hook::Name(site));
        }
        // A bounded timer schedules game-thread work, at most one job queued at a time (g_posted); chained
        // jobs are not a frame clock. It sleeps until Wake and stops again once a tick finds nothing pending.
        g_clock = new std::thread([] {
            for (;;) {
                {
                    std::unique_lock lock{ g_sleepMutex };
                    g_sleep.wait(lock, [] { return g_pacer.Wanted(); });
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(25));
                if (!g_posted.exchange(true)) {
                    // DMN-54: g_posted is cleared however the job ends, also when it throws or a full queue drops it
                    // unrun; otherwise the tick would stop for the rest of the session.
                    struct Posted
                    {
                        ~Posted() { g_posted = false; }
                    };
                    // The suite's frame pump: SKSE's task queues can run on worker threads in some load orders.
                    GameThread::Queue("the input tick", [posted = std::make_shared<Posted>()]() {
                        GameThread::Check("the input tick");
                        const auto begun = g_pacer.Begin();
                        Tick(); Launcher::Tick(); Hub::Tick(); SelfTest::Tick();
                        const bool busy = g_waiting.has_value() || g_sequence.Busy() || static_cast<bool>(g_done) || g_gameKey.has_value() || Launcher::Busy() || Hub::Busy() ||
                                          SelfTest::Busy();
                        if (g_pacer.Settle(busy, begun) && !g_loggedIdle) {
                            g_loggedIdle = true;
                            logger::info("DovahMenu: input tick idle; it runs again only for a relay or a launch");
                        }
                    });
                }
            }
        });
    }
    bool ControllerAvailable() { return g_controllerAvailable; }
}
