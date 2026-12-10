#pragma once
#include "features/menu/core/Keys.h"
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>
namespace DovahMenu::Input {
    using Done = std::function<void(bool)>;
    void Init();
    void Tick();
    // Something that needs the game-thread tick has started (a relay, a launch or a release deadline). The tick runs every 25 ms until nothing is pending, then sleeps until the next Wake.
    void Wake();
    // A save is loading (a_loaded false) or loaded, or a new game started (a_why: "a save load", ...). Forgets every held
    // controller combo state, logs it, and logs the first controller press afterwards and whether
    // DovahMenu passed it on. Game thread.
    void GameLoading(const char* a_why, bool a_loaded);
    bool GameIsForeground();
    void SendChord(const DovahMenu::Core::Keys::Chord& a_chord, Done a_done);
    // The self-test's Esc: one key tapped now, with no wait for menus and no relay rules. False when a key
    // is already being pressed or the game window is not in front. Game thread.
    bool PressKey(std::uint32_t a_scancode, Done a_done);
    // The controller combo is holding a button back from the game (DMN-18). Game thread.
    bool PadHeld();
    // The first open menu in front of the game (one that pauses it or shows a cursor; not the HUD or the
    // cursor, nor a_except), "" for none. Game thread.
    std::string MenuInFront(std::string_view a_except = {});
    // Every open menu, by name (DMN-30 compares these before and after a launch). Game thread.
    std::vector<std::string> OpenMenus();
    // Asks the game to close a menu through its UI message queue, as the game itself does (no key press).
    // The self-test's way to close a menu it left open (DMN-32). Game thread.
    void HideMenu(std::string_view a_menu);
    bool ControllerAvailable();

    // DMN-35: press another mod's hotkey (SKSE's code: 1-255 a keyboard key, 256-263 a mouse button) through the
    // game's own input: once nothing is in front of the game, its key-down goes into the event list the game's
    // input poll hands its input dispatcher, and its key-up the frame after, as a real press arrives. Every
    // input listener the game sends to sees it (SKSE's key registrations, Papyrus OnKeyDown, MCM Helper, other
    // plugins' input sinks). a_done(ok, detail) runs once, on the game thread, after the key-up went out.
    // False (a_done not run) when the input hook isn't installed or a press is already under way. Game thread.
    using KeyDone = std::function<void(bool, std::string)>;
    bool PressGameKey(std::uint32_t a_code, KeyDone a_done);
    bool GameKeyBusy();
    // DMN-35, for the self-test: a one-time listener on the game's input dispatcher, like any mod's. a_seen runs
    // on the game thread with what was in front of the game when a_code's key-down reached it ("" for nothing).
    // An empty a_seen removes the listener.
    void WatchKey(std::uint32_t a_code, std::function<void(std::string)> a_seen);
}
