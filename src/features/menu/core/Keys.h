#pragma once
// DirectInput scancodes by name, the spelling Magelight manifests use ("F11", "Home", "Numpad0",
// "Grave") plus letters, digits and the usual extras. Also the reverse, for display.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace DovahMenu::Core::Keys
{
    // "Home" -> 0xC7, "f3" -> 0x3D, "199" -> 0xC7. Case-insensitive. nullopt for unknown names,
    // "none", "off", "0" and "".
    std::optional<std::uint32_t> FromName(std::string_view a_name);

    // 0xC7 -> "Home"; "Key 0xNN" when the code has no name.
    std::string ToName(std::uint32_t a_scancode);

    // A key with modifiers held: "Shift+B", "Ctrl+Alt+M", "LeftShift+F3", or a plain key.
    struct Chord
    {
        std::vector<std::uint32_t> modifiers;  // scancodes held down first, in order
        std::uint32_t key = 0;                 // the key tapped last; 0 = no chord

        bool empty() const { return key == 0; }
    };

    // "Shift+B" -> {LeftShift}, B. Shift/Ctrl/Control/Alt mean the left-hand key; any named key
    // before the last '+' is a modifier. nullopt when the final key (or any modifier) is unknown.
    std::optional<Chord> ParseChord(std::string_view a_text);

    // {LeftShift}, B -> "Shift+B"; plain keys as ToName.
    std::string ChordName(const Chord& a_chord);

    // True when the two chords are the same keys as a player presses them: the same final key and the
    // same modifiers, in any order, with left and right Shift/Ctrl/Alt counted as one.
    bool SameKey(const Chord& a_left, const Chord& a_right);

    inline constexpr std::uint32_t kEscape = 0x01;
    inline constexpr std::uint32_t kHome = 0xC7;
    inline constexpr std::uint32_t kPageUp = 0xC9;  // Magelight's own toggle key: never bind it
}
