#pragma once

#include <functional>
#include <optional>
#include <string>

// Letters open on Skyrim's note paper with their composed text; collectible posters still open their picture in
// DovahHub. The pooled BOOK record holds a string-table index, so runtime text is supplied at OpenBookMenu instead.
namespace keepsakes::reading
{
    // kDataLoaded
    void Install();

    // a_handler(index) when the player opens the book whose local form ID is a_first + index, index < a_count
    void OnOpen(std::uint32_t a_first, std::uint32_t a_count, std::function<void(std::uint32_t)> a_handler, bool a_note = false);

    // A fully composed note, keyed by the book's full form ID; refreshed on delivery, save load and language change.
    // The display hook only reads this cache, so it never calls DovahHub or reads feature tables on another thread.
    void SetText(std::uint32_t a_form, std::string a_text);
    std::optional<std::string> Text(std::uint32_t a_form);  // what SetText holds for it
    void ClearTexts();
    bool NativeNotes();  // false if the hook could not be installed: retain the existing DovahHub reader

    // the last note the reader laid out with our text (the self-test, DKS-23, checks what the player would read)
    struct Shown
    {
        RE::FormID  form = 0;
        std::string text;
    };
    Shown LastShown();
}
