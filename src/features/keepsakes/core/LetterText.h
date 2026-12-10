#pragma once

#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/Mail.h"
#include "core/Outbox.h"

// A letter's words (DKS-13): a greeting, the body and a sign-off, from templates in each voice and in every language
// (tools/localization/catalog.txt). The body's slots: {0} the player, {1} the writer, {2} who or what it's about, {3}
// the place, {4} a line they once said, a title or an amount. Pure.
namespace keepsakes::mail
{
    struct Text
    {
        std::string greeting, body, signoff;
    };

    // DKS-48: a warranty letter's horse when the sale named none
    inline constexpr std::string_view kNoHorseName = "your horse#warranty";

    // the body's catalogue key for a letter (its trigger, voice and variant); "" when there's none for that voice
    std::string_view BodyKey(const Letter& a_letter);

    // every body, greeting and sign-off key, for the tests
    std::vector<std::string_view> AllKeys();

    // the letter in the language, its slots filled
    Text Compose(const Letter& a_letter, std::string_view a_language, std::string_view a_player);

    // The same words on Skyrim's note paper. Names and other substituted text are escaped as text, never markup.
    // An unused pooled book stays blank rather than showing another save's letter.
    std::string NotePage(const Letter* a_letter, std::string_view a_language, std::string_view a_player);

    // The hook for another writer (SkyrimNet, when it comes back): given the same facts, it may write the body in the
    // writer's own voice. nullopt, or no writer set, keeps the templates. Set by the plugin; nothing sets it today.
    using Writer = std::function<std::optional<std::string>(const Letter&, std::string_view a_language, std::string_view a_player)>;
    void SetWriter(Writer a_writer);

    // a pooled letter book's name: "A letter from Ysolda", or "Sealed letter" for a book no letter of this save is in
    // (the books are shared by every save: a name left from another save would be a leak)
    std::string BookName(const Letter* a_letter, std::string_view a_language);

    // its title in the tab and on its book: "A letter from Ysolda", or "An advert from Belethor"
    std::string Title(const Letter& a_letter, std::string_view a_language);

    // the line an answer adds about the player's own words (DKS-24), "" when it picked up nothing
    std::string About(const Letter& a_letter, std::string_view a_language);

    // a sealed letter of the player's on Skyrim's note paper: to whom, their own words as written (escaped), and their
    // name. A sealed book with no sealed letter of this save stays blank.
    std::string SealedPage(const Outgoing* a_letter, std::string_view a_language, std::string_view a_player);

    // the story's line for a letter read for the first time ("Ysolda wrote to congratulate me on my wedding.")
    std::string StoryLine(const Letter& a_letter, std::string_view a_language);
}
