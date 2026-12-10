#include "pch.h"
#include "Plugin.h"

#include "Letters.h"
#include "LettersShared.h"
#include "GameThread.h"
#include <chrono>
#include <map>
#include <thread>
#include "Bounties.h"
#include "Frames.h"
#include "Hub.h"
#include "Reading.h"
#include "Records.h"
#include "Saves.h"
#include "SelfTest.h"
#include "Util.h"
#include "core/CarePackage.h"
#include "core/Forms.h"
#include "core/GameDate.h"
#include "core/LetterText.h"
#include "core/Localization.h"
#include "core/Mail.h"
#include "core/Outbox.h"
#include "core/Senders.h"

// Letters: delivery (DKS-14, DKS-24). The pooled books, named for their letter, the courier who brings them, and the
// player's own letters, which go with the courier as soon as they're sealed (DKS-70).
namespace keepsakes::letters::detail
{
    namespace
    {
        std::set<std::uint32_t>    g_away;                 // DKS-27: sealed books out of the player's pack (dropped, stored, sold)

        std::optional<std::uint32_t> SealedBookOf(const RE::TESForm* a_form)
        {
            const auto* file = a_form ? a_form->GetFile(0) : nullptr;
            if (!file || file->GetFilename() != forms::kPlugin) return std::nullopt;
            const auto local = a_form->GetFormID() & 0xFFF;
            if (local < forms::kSealedFirst || local >= forms::kSealedFirst + forms::kSealedCount) return std::nullopt;
            return local - forms::kSealedFirst;
        }

        // A sealed book left the pack or came back to it. A letter follows its book: while the book is away it can't be
        // posted (the tab says so) and can be torn up. A copy of a letter torn up long ago, picked up again, is thrown
        // away and its book can be used once more.
        void BookMoved(std::uint32_t a_book, bool a_toPlayer)
        {
            if (!a_toPlayer) {
                if (g_outbox.ForBook(a_book)) {
                    g_away.insert(a_book);
                    logger::info("Letters: the sealed letter in book {} left the player's pack; it waits until it's back", a_book);
                    hub::Refresh();
                }
                return;
            }
            g_away.erase(a_book);
            if (g_outbox.ForBook(a_book)) {
                logger::info("Letters: the sealed letter in book {} is back in the player's pack", a_book);
                hub::Refresh();
                return;
            }
            if (g_outbox.Retired(a_book)) {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* bound = records::Form(forms::kSealedFirst + a_book) ? records::Form(forms::kSealedFirst + a_book)->As<RE::TESBoundObject>() : nullptr;
                if (player && bound) player->RemoveItem(bound, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
                g_outbox.Recovered(a_book);
                logger::info("Letters: the old copy of a torn-up letter (book {}) was picked up and thrown away; the book is free again", a_book);
            }
        }

        struct BookWatch final : RE::BSTEventSink<RE::TESContainerChangedEvent>
        {
            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent* a_event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
            {
                if (!a_event || !g_ready) return RE::BSEventNotifyControl::kContinue;
                const auto book = SealedBookOf(RE::TESForm::LookupByID(a_event->baseObj));
                if (!book) return RE::BSEventNotifyControl::kContinue;
                const bool from = a_event->oldContainer == 0x14, to = a_event->newContainer == 0x14;
                if (from != to) gamethread::Run("sealed book moved", [b = *book, to] { BookMoved(b, to); });
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    void InstallSealedWatch()
    {
        static BookWatch watch;
        if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) events->AddEventSink<RE::TESContainerChangedEvent>(&watch);
    }

    void FindAwayBooks()
    {
        g_away.clear();
        const auto carried = SealedInPack();
        for (const auto* o : g_outbox.Sealed())
            if (std::ranges::find(carried, o->book) == carried.end()) g_away.insert(o->book);
    }

    bool BookAway(std::uint32_t a_book) { return g_away.contains(a_book); }

    // ---- delivery, reading and the archive (DKS-14) -------------------------------------------------------------

    using ScriptObjectPtr = RE::BSTSmartPointer<RE::BSScript::Object>;

    // the courier quest's script (Skyrim.esm WICourier, WICourierScript), as DovahHub's Dismiss.cpp finds a quest's
    ScriptObjectPtr Courier()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* quest = data ? data->LookupForm<RE::TESQuest>(0x039F82, "Skyrim.esm") : nullptr;
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        if (!quest || !policy) return nullptr;
        const auto      handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, quest);
        ScriptObjectPtr object;
        if (handle == policy->EmptyHandle() || !vm->FindBoundObject(handle, "WICourierScript", object)) return nullptr;
        return object;
    }

    // WICourierScript.addItemToContainer(Form, int): the courier finds the player and hands it over
    bool GiveToCourier(RE::TESForm* a_form, std::int32_t a_count)
    {
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        auto  courier = Courier();
        if (!vm || !courier || !a_form) return false;
        std::unique_ptr<RE::BSScript::IFunctionArguments> arguments{ RE::MakeFunctionArguments(std::move(a_form), std::move(a_count)) };
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> none;
        return vm->DispatchMethodCall(courier, "addItemToContainer", arguments.get(), none);
    }

    std::vector<std::uint32_t> BooksInPack()
    {
        std::vector<std::uint32_t> held;
        auto*                      player = RE::PlayerCharacter::GetSingleton();
        if (!player) return held;
        for (const auto& [object, count] : player->GetInventoryCounts()) {
            const auto* file = object && count > 0 ? object->GetFile(0) : nullptr;
            if (!file || file->GetFilename() != forms::kPlugin) continue;
            const auto local = object->GetFormID() & 0xFFF;
            if (local >= forms::kLetterFirst && local < forms::kLetterFirst + forms::kLetterCount) held.push_back(local - forms::kLetterFirst);
        }
        return held;
    }

    // a pooled book shows its sender and the same words as the archive, ready before the player opens it
    void NameBook(std::uint32_t a_book, const mail::Letter* a_letter)
    {
        auto* form = records::Form(forms::kLetterFirst + a_book);
        auto* full = form ? form->As<RE::TESFullName>() : nullptr;
        if (full) full->SetFullName(mail::BookName(a_letter, util::Language()).c_str());
        if (form) reading::SetText(form->GetFormID(), mail::NotePage(a_letter, util::Language(), PlayerName()));
    }
    void NameBook(const mail::Letter& a_letter)
    {
        if (a_letter.book != mail::Letter::kNoBook) NameBook(a_letter.book, &a_letter);
    }

    // every book: this save's letter in it, or the plain name (never a sender from another save)
    void NameBooks()
    {
        for (std::uint32_t b = 0; b < forms::kLetterCount; ++b) NameBook(b, g_mail.ForBook(b));
        NameSealedBooks();
    }

    // ---- the player's own sealed letters (DKS-24) ----

    std::vector<std::uint32_t> SealedInPack()
    {
        std::vector<std::uint32_t> held;
        auto*                      player = RE::PlayerCharacter::GetSingleton();
        if (!player) return held;
        for (const auto& [object, count] : player->GetInventoryCounts()) {
            const auto* file = object && count > 0 ? object->GetFile(0) : nullptr;
            if (!file || file->GetFilename() != forms::kPlugin) continue;
            const auto local = object->GetFormID() & 0xFFF;
            if (local >= forms::kSealedFirst && local < forms::kSealedFirst + forms::kSealedCount) held.push_back(local - forms::kSealedFirst);
        }
        return held;
    }

    // each sealed book: "Letter to Ysolda" and the player's own words, or the plain name and a blank page
    void NameSealedBooks()
    {
        const auto lang = util::Language();
        for (std::uint32_t b = 0; b < forms::kSealedCount; ++b) {
            auto*       form = records::Form(forms::kSealedFirst + b);
            auto*       full = form ? form->As<RE::TESFullName>() : nullptr;
            const auto* letter = g_outbox.ForBook(b);
            if (full) full->SetFullName((letter ? Format("Letter to {0}", lang, { letter->toName }) : std::string(Translate("Your letter#book", lang))).c_str());
            if (form) reading::SetText(form->GetFormID(), mail::SealedPage(letter, lang, PlayerName()));
        }
    }

    std::size_t PostSealed(std::string_view a_by)
    {
        auto*      player = RE::PlayerCharacter::GetSingleton();
        const auto carried = SealedInPack();
        const auto now = util::Now();
        std::size_t posted = 0;
        // DKS-70: the letter goes whether its book is in the pack or not (it was paid for when it was sealed); a book still
        // carried leaves the pack with it
        for (auto* o : g_outbox.Sealed()) {
            const auto book = o->book;
            g_outbox.Post(o->id, now);
            if (std::ranges::find(carried, book) != carried.end())
                if (auto* bound = records::Form(forms::kSealedFirst + book) ? records::Form(forms::kSealedFirst + book)->As<RE::TESBoundObject>() : nullptr;
                    bound && player)
                    player->RemoveItem(bound, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            logger::info("Letters: the player's letter to {} posted ({}); due on day {:.1f}", o->toName, a_by, o->arrives);
            ++posted;
        }
        if (posted) {
            NameSealedBooks();
            hub::Refresh();
        }
        return posted;
    }

    // one waiting letter (whose day has come, within the limits) handed over by the courier (DKS-70: no mailbox keeps
    // it back). False when none was.
    bool SendOne()
    {
        const auto settings = hub::Current();
        if (!settings.letters || !records::Ready()) return false;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->GetParentCell()) return false;
        const auto now = util::Now();
        auto*      letter = g_mail.Next(now, { settings.lettersPerDay, settings.lettersPerWeek });
        for (const auto& d : g_mail.dropped) Log(d, "dropped (stale)");
        if (!letter) return false;
        // DKS-19: a named sender may have died, been disabled or been reanimated while the letter waited
        if (const auto why = CannotWrite(letter->from); !letter->from.empty() && !why.empty()) {
            Log(*letter, std::format("dropped: {} is {} now", letter->fromName, why));
            g_mail.Drop(letter->id);
            hub::Refresh();
            return false;
        }
        const auto inPack = BooksInPack();
        const auto book = g_mail.FreeBook(forms::kLetterCount, inPack);
        if (!book) {
            Log(*letter, "waiting: every letter book is still sealed in your pack");
            return false;
        }
        auto* form = records::Form(forms::kLetterFirst + *book);
        auto* bound = form ? form->As<RE::TESBoundObject>() : nullptr;
        if (!bound) return false;
        // a book reused while the player still carries its old (read) letter: that copy goes back; the letter itself
        // stays in the archive
        if (std::ranges::find(inPack, *book) != inPack.end()) {
            player->RemoveItem(bound, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            logger::info("Letters: book {} taken back for a new letter (its old letter was read; it stays in the archive)", *book);
        }
        g_mail.MarkSent(letter->id, *book, now);
        walls::OnLetterSent(*letter);  // DKS-63: the Jarl's and the steward's letters bring a charter
        NameBook(*letter);
        const bool courier = GiveToCourier(form, 1);
        if (courier && letter->gold > 0) GiveToCourier(RE::TESForm::LookupByID(0x0000000F), letter->gold);  // Gold001
        // DKS-65: a care package travels with its letter
        const auto  gift = letter->care ? mail::GiftOf(static_cast<mail::Trade>(letter->care)) : std::nullopt;
        auto* const giftItem = gift ? RE::TESForm::LookupByID<RE::TESBoundObject>(gift->form) : nullptr;
        if (courier && giftItem) GiveToCourier(giftItem, static_cast<std::int32_t>(gift->count));
        if (!courier) {
            // with no courier script (another mod replaced it): straight into the pack
            player->AddObjectToContainer(bound, nullptr, 1, nullptr);
            if (letter->gold > 0) player->AddObjectToContainer(RE::TESForm::LookupByID<RE::TESBoundObject>(0x0000000F), nullptr, letter->gold, nullptr);
            if (giftItem) player->AddObjectToContainer(giftItem, nullptr, static_cast<std::int32_t>(gift->count), nullptr);
            util::Notify("A letter has reached you.");
        }
        Log(*letter, std::format("sent in book {} by {}", *book, courier ? "the courier" : "hand (no courier script found)"));
        hub::Refresh();
        return true;
    }

    // DKS-70: every letter comes by courier, wherever the player is
    void TrySend() { SendOne(); }

}

namespace keepsakes::letters
{
    using namespace detail;

    void TrySendForTest() { TrySend(); }

    bool SentForTest(std::uint32_t a_letter)
    {
        const auto* l = g_mail.Find(a_letter);
        return l && l->sent >= 0;
    }

    std::uint32_t QueueAnswerForTest(std::string& a_why)
    {
        if (!hub::Current().letters) {
            a_why = "letters are switched off";
            return 0;
        }
        mail::Letter l;
        l.trigger = mail::Trigger::ReplyKeepInTouch;  // an answer: whatever the day's and the week's limits
        l.voice = mail::Voice::Warm;
        l.fromName = "Self-test";
        l.key = std::format("selftest:answer:{:.4f}", util::Now());
        const auto* queued = g_mail.Queue(std::move(l), util::Now());
        if (!queued) a_why = "the queue refused it";
        return queued ? queued->id : 0;
    }

    std::string StateForTest(std::uint32_t a_outgoing)
    {
        const auto* o = g_outbox.Find(a_outgoing);
        if (!o) return "gone";
        switch (o->state) {
        case mail::Outgoing::State::Sealed: return "sealed";
        case mail::Outgoing::State::OnItsWay: return "on its way";
        case mail::Outgoing::State::Delivered: return "delivered";
        case mail::Outgoing::State::Returned: return "returned";
        }
        return "?";
    }

    TestBook HandOverForTest(std::uint32_t a_letter)
    {
        TestBook t;
        t.letter = a_letter;
        auto* letter = g_mail.Find(a_letter);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!letter || !player) {
            t.why = "no such letter";
            return t;
        }
        const auto inPack = BooksInPack();
        const auto book = g_mail.FreeBook(forms::kLetterCount, inPack);
        if (!book || std::ranges::find(inPack, *book) != inPack.end()) {
            t.why = "every letter book is in the pack";
            return t;
        }
        auto* form = records::Form(forms::kLetterFirst + *book);
        auto* bound = form ? form->As<RE::TESBoundObject>() : nullptr;
        if (!bound) {
            t.why = "the letter book isn't loaded";
            return t;
        }
        g_mail.MarkSent(letter->id, *book, util::Now());
        NameBook(*letter);
        player->AddObjectToContainer(bound, nullptr, 1, nullptr);
        t.book = *book;
        t.form = form->GetFormID();
        Log(*letter, std::format("handed over by the self-test in book {} (the courier's walk is skipped)", *book));
        return t;
    }

    std::string CheckBook(const TestBook& a_book)
    {
        const auto* letter = g_mail.Find(a_book.letter);
        if (!letter || letter->book != a_book.book) return "the letter isn't in that book";
        const auto inPack = BooksInPack();
        if (std::ranges::find(inPack, a_book.book) == inPack.end()) return "the book isn't in the player's pack";
        const auto* form = RE::TESForm::LookupByID(a_book.form);
        const char* name = form ? form->GetName() : nullptr;
        if (!name || mail::BookName(letter, util::Language()) != name) return std::format("the book is called \"{}\"", name ? name : "");
        const auto text = reading::Text(a_book.form);
        if (!text || text->size() < 40) return "the note's text isn't ready";
        if (selftest::HasPlaceholder(*text)) return "the note's text has a {n} left in it";
        return {};
    }
}
