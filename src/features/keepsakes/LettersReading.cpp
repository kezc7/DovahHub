#include "pch.h"
#include "Plugin.h"

#include "Letters.h"
#include "LettersShared.h"
#include "GameThread.h"
#include <chrono>
#include <map>
#include <thread>
#include "Bounties.h"
#include "Hub.h"
#include "Reading.h"
#include "Records.h"
#include "Saves.h"
#include "SelfTest.h"
#include "Util.h"
#include "core/Forms.h"
#include "core/GameDate.h"
#include "core/LetterText.h"
#include "core/Localization.h"
#include "core/Mail.h"
#include "core/Outbox.h"
#include "core/Senders.h"
#include "core/Threads.h"

// Letters: reading (DKS-14, DKS-21). A letter opened as a note, the tab's rows and People's section.
namespace keepsakes::letters::detail
{
    std::string DateWords(double a_days)
    {
        auto* calendar = RE::Calendar::GetSingleton();
        if (!calendar) return {};
        const gamedate::Date now{ static_cast<int>(calendar->GetYear()), static_cast<int>(calendar->GetMonth()), static_cast<int>(calendar->GetDay()) };
        return gamedate::Words(gamedate::At(a_days, now, calendar->GetDaysPassed()), util::Language());
    }

    void Read(std::uint32_t a_book)
    {
        auto* letter = g_mail.ForBook(a_book);
        if (!letter) {
            logger::warn("Letters: book {} has no letter", a_book);
            return;
        }
        if (g_mail.MarkRead(letter->id, util::Now())) {
            logger::info("Letters: read for the first time: {} from {}", mail::Name(letter->trigger), letter->fromName);
            if (selftest::Running()) logger::info("Letters: no Library entry or story event (the self-test's letter)");
            else if (const auto* hub = hub::Api(); hub && hub::Module()) {
                const auto title = mail::Title(*letter, util::Language());  // "An advert from Belethor" for his (DKS-20)
                if (DOVAHHUB_API::HasKeepsakes(hub)) {
                    auto entry = json::Value::Obj();
                    entry.Set("key", json::Value::Str(std::format("letter:{}", letter->id)));
                    entry.Set("title", json::Value::Str(title));
                    entry.Set("kind", json::Value::Str("letter"));
                    if (!letter->from.empty()) entry.Set("subject", json::Value::Str(letter->from));
                    entry.Set("days", json::Value::Num(letter->sent));
                    logger::info("Letters: Library entry: {}", static_cast<int>(hub->AddLibraryEntry(hub::Module(), entry.Dump().c_str())));
                }
                if (DOVAHHUB_API::Has095(hub)) {
                    auto e = json::Value::Obj();
                    e.Set("key", json::Value::Str(std::format("letter:{}", letter->id)));
                    e.Set("kind", json::Value::Str("note"));
                    e.Set("subject", json::Value::Str(letter->fromName));
                    e.Set("text", json::Value::Str(mail::StoryLine(*letter, util::Language())));
                    logger::info("Letters: story \"{}\": {}", mail::Name(letter->trigger), static_cast<int>(hub->AddStoryEvent(hub::Module(), e.Dump().c_str())));
                }
            }
        }
        hub::Refresh();
        if (!reading::NativeNotes()) hub::Open("letters", std::format("letter:{}", letter->id));
    }


    // DKS-33: Skald's Mail sends the game's courier to a mailbox instead of to the player, so a letter handed to the
    // courier waits there
    bool SkaldsMail()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        return data && data->LookupModByName("SkaldsMail.esp");
    }

    // where a letter that was sent but not yet read is: in the pack, or still with the courier (DKS-33)
    std::string WhereIs(const mail::Letter& a_letter, const std::vector<std::uint32_t>& a_inPack, std::string_view a_lang)
    {
        if (mail::Where(a_letter, a_inPack) == mail::Whereabouts::InPack) return std::string(Translate("In your pack, not yet read", a_lang));
        return Format(SkaldsMail() ? "With the courier since the {0}. With Skald's Mail, look in your mailbox." : "With the courier since the {0}",
            a_lang, { DateWords(a_letter.sent) });
    }

    // when a waiting letter should arrive (DKS-33), from the queue played forward
    std::string Arrives(double a_days, std::string_view a_lang)
    {
        if (a_days < 1.0 / 24.0) return std::string(Translate("On its way, arrives with the next delivery", a_lang));
        if (a_days < 1.5) return std::string(Translate("On its way, arrives in about a day", a_lang));
        return Format("On its way, arrives in about {0} days", a_lang, { std::to_string(static_cast<int>(a_days + 0.5)) });
    }

    // DKS-55: the threads of the rows Items() listed last, for AddThreads (game thread)
    static std::vector<mail::Thread> g_threads;

    json::Value Items()
    {
        const auto lang = util::Language();
        const auto player = PlayerName();
        std::vector<const mail::Letter*> sent;
        for (const auto& l : g_mail.All())
            if (l.sent >= 0) sent.push_back(&l);
        const auto inPack = BooksInPack();
        // by person, then the newest first
        std::ranges::stable_sort(sent, [](const mail::Letter* a, const mail::Letter* b) {
            return a->fromName != b->fromName ? a->fromName < b->fromName : a->sent > b->sent;
        });
        // DKS-22: the player's own letters beside the ones received, by person, the newest first
        struct Row
        {
            std::string     name;
            double          days;
            json::Value     item;
            mail::ThreadRow thread;  // DKS-55: whom it's with, and where it is
        };
        std::vector<Row> rows;
        // DKS-55: every row says whom it's with and which box it's in, so the page can group and filter them
        const auto tag = [](json::Value& a_item, const mail::ThreadRow& a_row) {
            a_item.Set("with", json::Value::Str(mail::ThreadId(a_row)));
            a_item.Set("withName", json::Value::Str(a_row.name));
            a_item.Set("box", json::Value::Str(std::string(mail::BoxName(a_row.box))));
            a_item.Set("unread", json::Value::Boolean(a_row.unread));
        };
        for (const auto& o : g_outbox.All()) {
            auto item = json::Value::Obj();
            item.Set("id", json::Value::Str(std::format("sent:{}", o.id)));
            item.Set("title", json::Value::Str(Format("Letter to {0}", lang, { o.toName })));
            const auto meta = o.state == mail::Outgoing::State::Sealed    ? std::string(Translate(BookAway(o.book) ? "Sealed, but not in your pack" : "Sealed, in your pack", lang)) :
                              o.state == mail::Outgoing::State::OnItsWay  ? Format("On its way, due on the {0}", lang, { DateWords(o.arrives) }) :
                              o.state == mail::Outgoing::State::Delivered ? Format("Delivered on the {0}", lang, { DateWords(o.settled) }) :
                                                                             Format("Came back on the {0}", lang, { DateWords(o.settled) });
            item.Set("meta", json::Value::Str(meta));
            auto lines = json::Value::Arr();
            lines.Push(json::Value::Str(Format("What it's for: {0}", lang, { std::string(Translate(mail::PurposeKey(o.purpose), lang)) })));
            if (!o.homeName.empty()) lines.Push(json::Value::Str(Format("Invited to {0}", lang, { o.homeName })));
            switch (o.visit) {
            case mail::Outgoing::Visit::Accepted: lines.Push(json::Value::Str(Format("Coming on the {0}", lang, { DateWords(o.visitDay) }))); break;
            case mail::Outgoing::Visit::Declined: lines.Push(json::Value::Str(std::string(Translate("They declined.", lang)))); break;
            case mail::Outgoing::Visit::Arrived: lines.Push(json::Value::Str(std::string(Translate("Visiting now", lang)))); break;
            case mail::Outgoing::Visit::Over: lines.Push(json::Value::Str(Format("Visited on the {0}", lang, { DateWords(o.arrived) }))); break;
            case mail::Outgoing::Visit::Missed:
                lines.Push(json::Value::Str(Format("Came on the {0}, but you weren't home", lang, { DateWords(o.visitDay) })));
                break;
            case mail::Outgoing::Visit::None: break;
            }
            if (!o.text.empty()) lines.Push(json::Value::Str(o.text));
            if (o.gold > 0) lines.Push(json::Value::Str(Format("Gold sent: {0}", lang, { std::to_string(o.gold) })));
            lines.Push(json::Value::Str(Format("Written on the {0}", lang, { DateWords(o.written) })));
            item.Set("lines", std::move(lines));
            const mail::ThreadRow thread{ o.to, o.toName, mail::Box::Sent, false };
            tag(item, thread);
            rows.push_back({ o.toName, o.written, std::move(item), thread });
        }
        for (const auto* l : sent) {
            auto item = json::Value::Obj();
            item.Set("id", json::Value::Str(std::format("letter:{}", l->id)));
            item.Set("title", json::Value::Str(mail::Title(*l, lang)));
            item.Set("meta", json::Value::Str(l->read >= 0 ? Format("Received on the {0}", lang, { DateWords(l->sent) }) : WhereIs(*l, inPack, lang)));
            const auto text = mail::Compose(*l, lang, player);
            auto       lines = json::Value::Arr();
            lines.Push(json::Value::Str(text.greeting));
            lines.Push(json::Value::Str(text.body));
            lines.Push(json::Value::Str(text.signoff));
            item.Set("lines", std::move(lines));
            // a letter came back is the courier's, but it belongs with the person it was for
            const bool             returned = l->trigger == mail::Trigger::Returned;
            const mail::ThreadRow thread{ returned ? std::string() : l->from, returned ? l->subject : l->fromName, mail::Box::Inbox, l->read < 0 };
            tag(item, thread);
            // DKS-55: a named writer who can still take a letter can be answered from the card
            if (!returned && !l->from.empty() && CannotWrite(l->from).empty()) item.Set("replyTo", json::Value::Str(l->from));
            rows.push_back({ thread.name, l->sent, std::move(item), thread });
        }
        // DKS-33: letters still waiting, with when each should arrive; their words stay sealed until then
        const auto settings = hub::Current();
        for (const auto& arrival : g_mail.Arrivals(util::Now(), { settings.lettersPerDay, settings.lettersPerWeek })) {
            const auto* l = g_mail.Find(arrival.id);
            if (!l) continue;
            auto item = json::Value::Obj();
            item.Set("id", json::Value::Str(std::format("waiting:{}", l->id)));
            item.Set("title", json::Value::Str(mail::Title(*l, lang)));
            item.Set("meta", json::Value::Str(Arrives(arrival.days, lang)));
            auto lines = json::Value::Arr();
            lines.Push(json::Value::Str(std::string(Translate("It hasn't reached you yet.", lang))));
            item.Set("lines", std::move(lines));
            const bool             returned = l->trigger == mail::Trigger::Returned;
            const mail::ThreadRow thread{ returned ? std::string() : l->from, returned ? l->subject : l->fromName, mail::Box::Waiting, false };
            tag(item, thread);
            rows.push_back({ thread.name, util::Now() + arrival.days, std::move(item), thread });
        }
        std::ranges::stable_sort(rows, [](const Row& a, const Row& b) { return a.name != b.name ? a.name < b.name : a.days > b.days; });
        auto                         items = json::Value::Arr();
        std::vector<mail::ThreadRow> threads;
        for (auto& row : rows) {
            items.Push(std::move(row.item));
            threads.push_back(std::move(row.thread));
        }
        g_threads = mail::Threads(threads);
        return items;
    }

    // DKS-55: one line a person for the page's groups, from the rows the last Items() listed
    void AddThreads(json::Value& a_page)
    {
        auto list = json::Value::Arr();
        for (const auto& t : g_threads) {
            auto row = json::Value::Obj();
            row.Set("id", json::Value::Str(t.id));
            row.Set("name", json::Value::Str(t.name));
            row.Set("letters", json::Value::Num(t.letters));
            row.Set("unread", json::Value::Num(t.unread));
            row.Set("waiting", json::Value::Num(t.waiting));
            row.Set("sent", json::Value::Num(t.sent));
            list.Push(std::move(row));
        }
        a_page.Set("threads", std::move(list));
    }

    // DovahHub's People, beside a person: their letters
    json::Value PeopleRows(const json::Value& a_payload)
    {
        const auto lang = util::Language();
        const auto key = a_payload["actor"].IsString() ? a_payload["actor"].AsString() : "";
        std::size_t count = 0;
        double      last = -1;
        for (const auto& l : g_mail.All())
            if (l.sent >= 0 && l.from == key) ++count, last = std::max(last, l.sent);
        auto rows = json::Value::Arr();
        if (!count) return rows;
        auto a = json::Value::Obj();
        a.Set("label", json::Value::Str(std::string(Translate("Letters", lang))));
        a.Set("value", json::Value::Str(std::to_string(count)));
        rows.Push(std::move(a));
        auto b = json::Value::Obj();
        b.Set("label", json::Value::Str(std::string(Translate("Last letter", lang))));
        b.Set("value", json::Value::Str(DateWords(last)));
        rows.Push(std::move(b));
        return rows;
    }
}

namespace keepsakes::letters
{
    using namespace detail;

    bool WasRead(std::uint32_t a_letter)
    {
        const auto* letter = g_mail.Find(a_letter);
        return letter && letter->read >= 0;
    }

    std::string OpenForTest(const TestBook& a_book, bool a_direct)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* book = RE::TESForm::LookupByID<RE::TESObjectBOOK>(a_book.form);
        if (!player || !book) return "no book";
        if (!a_direct) {
            // as the inventory does when the player reads it
            auto* equip = RE::ActorEquipManager::GetSingleton();
            if (!equip) return "no equip manager";
            equip->EquipObject(player, book);
            return {};
        }
        // the reader's own entry (BookMenu::OpenBookMenu, the function the note hook wraps)
        RE::BSString description;
        book->GetDescription(description, book);
        port::OpenBookMenu(description, nullptr, nullptr, book, RE::NiPoint3{}, RE::NiMatrix3{}, 1.0f, true);  // DHUB-217
        return {};
    }
}
