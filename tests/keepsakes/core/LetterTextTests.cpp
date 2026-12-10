#include "Harness.h"

#include "core/LetterText.h"
#include "core/Localization.h"

using namespace keepsakes;
using namespace keepsakes::mail;

namespace
{
    Letter L(Trigger a_trigger, Voice a_voice, std::uint32_t a_variant = 0)
    {
        Letter l;
        l.trigger = a_trigger;
        l.voice = a_voice;
        l.variant = a_variant;
        l.fromName = "Ysolda";
        l.subject = "Lydia";
        l.place = "Whiterun Hold";
        l.extra = "I'd like to own the market stall one day.";
        return l;
    }
}

TEST("letters: every template, greeting and sign-off is a catalogue key")
{
    for (const auto key : AllKeys()) CHECK(HasKey(key));
    for (const auto trigger : { Trigger::Married, Trigger::Adopted, Trigger::BoughtHome, Trigger::Thane, Trigger::KilledKin, Trigger::FollowerDied,
             Trigger::LongAway, Trigger::FriendRankRose, Trigger::Milestone, Trigger::Posters, Trigger::Warranty, Trigger::Nazeem, Trigger::Belethor }) {
        CHECK(!StoryLine(L(trigger, Voice::Warm), "en").empty());
        CHECK(StoryLine(L(trigger, Voice::Warm), "en").find('{') == std::string::npos);
    }
}

TEST("letters: composed with every slot filled, in every language")
{
    for (const auto language : kLanguageCodes) {
        for (const auto& [trigger, voice] : { std::pair{ Trigger::Married, Voice::Warm }, std::pair{ Trigger::KilledKin, Voice::Threat },
                 std::pair{ Trigger::Thane, Voice::Formal }, std::pair{ Trigger::LongAway, Voice::Child }, std::pair{ Trigger::Posters, Voice::Rough },
                 std::pair{ Trigger::Warranty, Voice::Rough }, std::pair{ Trigger::Nazeem, Voice::Snob }, std::pair{ Trigger::Belethor, Voice::Merchant } }) {
            for (std::uint32_t v = 0; v < 2; ++v) {
                const auto t = Compose(L(trigger, voice, v), language, "Dovahkiin");
                CHECK(!t.body.empty() && !t.greeting.empty() && !t.signoff.empty());
                CHECK(t.body.find('{') == std::string::npos && t.greeting.find('{') == std::string::npos && t.signoff.find('{') == std::string::npos);
            }
        }
    }
    const auto t = Compose(L(Trigger::Married, Voice::Warm, 1), "en", "Dovahkiin");
    CHECK(t.greeting == "Dear Dovahkiin,");
    CHECK(t.body.find("Lydia") != std::string::npos);
    CHECK(t.signoff == "Your friend, Ysolda");
    CHECK(Compose(L(Trigger::LongAway, Voice::Warm), "en", "x").signoff == "With love, Ysolda");
    CHECK(Compose(L(Trigger::KilledKin, Voice::Threat), "en", "x").signoff == "Someone who remembers.");
}

TEST("letters: a quoted line only when there is one; a voice without a template falls back")
{
    auto l = L(Trigger::FriendRankRose, Voice::Warm, 1);
    CHECK(Compose(l, "en", "x").body.find("market stall") != std::string::npos);
    l.extra.clear();
    CHECK(Compose(l, "en", "x").body.find("paths crossed") != std::string::npos);
    // no child's template for a wedding: the warm one is used
    CHECK(!Compose(L(Trigger::Married, Voice::Child), "en", "x").body.empty());
    CHECK(BodyKey(L(Trigger::Married, Voice::Child)).empty());
}

TEST("letters: another writer can take the body, and nullopt keeps the template")
{
    SetWriter([](const Letter& a_letter, std::string_view, std::string_view) -> std::optional<std::string> {
        if (a_letter.trigger == Trigger::Thane) return std::string("A letter in the Jarl's own words.");
        return std::nullopt;
    });
    CHECK(Compose(L(Trigger::Thane, Voice::Formal), "en", "x").body == "A letter in the Jarl's own words.");
    CHECK(Compose(L(Trigger::Married, Voice::Warm), "en", "x").body.find("Lydia") != std::string::npos);
    SetWriter(nullptr);
    CHECK(Compose(L(Trigger::Thane, Voice::Formal), "en", "x").body.find("Whiterun Hold") != std::string::npos);
}

TEST("letters: native notes carry the archive's words in every language")
{
    for (const auto language : kLanguageCodes) {
        for (const auto trigger : { Trigger::Married, Trigger::Thane, Trigger::Warranty, Trigger::Nazeem, Trigger::Belethor }) {
            auto letter = L(trigger, trigger == Trigger::Nazeem ? Voice::Snob : trigger == Trigger::Belethor ? Voice::Merchant : Voice::Warm);
            letter.book = 0;
            const auto words = Compose(letter, language, "Dovahkiin");
            const auto page = NotePage(&letter, language, "Dovahkiin");
            CHECK(page.find(words.greeting) != std::string::npos);
            CHECK(page.find(words.body) != std::string::npos);
            CHECK(page.find(words.signoff) != std::string::npos);
            CHECK(page.find("$HandwrittenFont") != std::string::npos);
        }
    }
}

TEST("letters: names and quoted text cannot inject markup into the native note")
{
    auto letter = L(Trigger::Married, Voice::Warm);
    letter.book = 0;
    letter.fromName = "Ysolda & <friend>";
    SetWriter([](const Letter&, std::string_view, std::string_view) -> std::optional<std::string> {
        return "<img src='bad'> & a line\nAnother line\r\nLast line";
    });
    const auto page = NotePage(&letter, "en", "Player <name>");
    SetWriter(nullptr);
    CHECK(page.find("Dear Player &lt;name&gt;,") != std::string::npos);
    CHECK(page.find("Ysolda &amp; &lt;friend&gt;") != std::string::npos);
    CHECK(page.find("&lt;img src='bad'&gt; &amp; a line<br>Another line<br>Last line") != std::string::npos);
    CHECK(page.find("<img") == std::string::npos);
}

TEST("letters: pooled notes follow the current letter and forget another save's words")
{
    Mail mail;
    auto first = L(Trigger::Married, Voice::Warm);
    first.key = "first";
    const auto id = mail.Queue(first, 1)->id;
    mail.MarkSent(id, 3, 1);
    CHECK(NotePage(mail.ForBook(3), "en", "x").find("Ysolda") != std::string::npos);
    mail.MarkRead(id, 2);
    auto second = L(Trigger::Thane, Voice::Formal);
    second.key = "second";
    second.fromName = "The Jarl";
    const auto next = mail.Queue(second, 3)->id;
    mail.MarkSent(next, 3, 3);
    const auto page = NotePage(mail.ForBook(3), "en", "x");
    CHECK(page.find("The Jarl") != std::string::npos && page.find("Ysolda") == std::string::npos);
    mail.Clear();
    CHECK(NotePage(mail.ForBook(3), "en", "x") == "<p align='center'>~</p>");
    CHECK(NotePage(&first, "en", "x") == "<p align='center'>~</p>");  // not yet assigned a book
}

TEST("letters: the warranty letter opens with the spam call, names the horse, and is signed by the stablemaster")
{
    auto l = L(Trigger::Warranty, Voice::Rough, 0);
    l.fromName = "Skulvar Sable-Hilt";
    l.subject = "Frost";
    const auto en = Compose(l, "en", "Dovahkiin");
    CHECK(en.body.starts_with("I've been trying to reach you about your horse's extended warranty."));
    CHECK(en.body.find("Frost") != std::string::npos && en.body.find("Never dragons.") != std::string::npos);
    CHECK(en.signoff == "Yours, Skulvar Sable-Hilt");
    l.variant = 1;
    CHECK(Compose(l, "en", "x").body.find("dragons, giants") != std::string::npos);
    // every language has both variants, with the horse's name in them
    for (const auto language : kLanguageCodes)
        for (std::uint32_t v = 0; v < 2; ++v) {
            l.variant = v;
            const auto t = Compose(l, language, "x");
            CHECK(t.body.find("Frost") != std::string::npos && t.body.find('{') == std::string::npos);
            if (language != std::string_view("en")) CHECK(t.body != Compose(l, "en", "x").body);
        }
}

TEST("letters: a warranty letter for a horse with no name says your horse, in the letter that can (DKS-48)")
{
    auto l = L(Trigger::Warranty, Voice::Rough, 0);
    l.subject.clear();
    const auto en = Compose(l, "en", "x");
    CHECK(en.body.starts_with("This is my final notice about the extended warranty on your horse."));
    for (const auto language : kLanguageCodes) {
        const auto t = Compose(l, language, "x");
        CHECK(!t.body.empty() && t.body.find('{') == std::string::npos);
        CHECK(t.body.find(std::string(keepsakes::Translate(kNoHorseName, language))) != std::string::npos);
    }
}

TEST("letters: Nazeem congratulates, after a fashion, and asks about the Cloud District by the game's own name")
{
    auto l = L(Trigger::Nazeem, Voice::Snob, 0);
    l.fromName = "Nazeem";
    const auto en = Compose(l, "en", "Dovahkiin");
    CHECK(en.greeting == "My dear Dovahkiin," && en.signoff == "From the Cloud District, Nazeem");
    CHECK(en.body.find("Cloud District") != std::string::npos && en.body.ends_with("No. I didn't think so."));
    // our own lines: his famous one is pointed at, never repeated
    for (std::uint32_t v = 0; v < 2; ++v) {
        l.variant = v;
        const auto body = Compose(l, "en", "x").body;
        CHECK(body.find("Oh, what am I saying") == std::string::npos && body.find("very often") == std::string::npos);
    }
    // the district by the game's own name in each language that has one
    // escaped UTF-8: "Quartier des nu\xc3\xa9es", and the Chinese and Japanese names
    const std::pair<const char*, const char*> names[] = { { "fr", "Quartier des nu\xc3\xa9" "es" }, { "de", "Wolkenbezirk" }, { "it", "distretto delle nuvole" },
        { "es", "Distrito de la nube" }, { "pl", "Dzielnicy Chmur" }, { "zh-CN", "\xe9\x9b\xb2\xe9\xa0\x82\xe5\x8d\x80" }, { "ja", "\xe9\x9b\xb2\xe5\x9c\xb0\xe5\x8c\xba" } };
    for (const auto& [language, cloud] : names)
        for (std::uint32_t v = 0; v < 2; ++v) {
            l.variant = v;
            CHECK(Compose(l, language, "x").body.find(cloud) != std::string::npos);
        }
}

TEST("letters: Belethor's advert opens with the sister, sells everything, and is titled an advert")
{
    auto l = L(Trigger::Belethor, Voice::Merchant, 0);
    l.fromName = "Belethor";
    l.book = 3;
    const auto en = Compose(l, "en", "Dovahkiin");
    CHECK(en.greeting == "Valued customer," && en.signoff == "Belethor, Belethor's General Goods");
    for (std::uint32_t v = 0; v < 2; ++v) {
        l.variant = v;
        const auto body = Compose(l, "en", "x").body;
        CHECK(body.starts_with("FOR SALE: one sister. Just kidding, I don't have a sister. But if I did..."));
        CHECK(body.find("I'd sell her in a second") == std::string::npos);  // his line, pointed at, never repeated
        for (const auto language : kLanguageCodes) CHECK(Compose(l, language, "x").body.find('{') == std::string::npos);
    }
    CHECK(Title(l, "en") == "An advert from Belethor" && BookName(&l, "en") == "An advert from Belethor");
    CHECK(Title(L(Trigger::Married, Voice::Warm), "en") == "A letter from Ysolda");
    // the shop by the game's own name: German and Spanish
    CHECK(Compose(l, "de", "x").signoff == "Belethor, Belethors Gemischtwaren");
    CHECK(Compose(l, "es", "x").signoff == "Belethor, Almac\xc3\xa9n de Belethor");
}
