#include "Harness.h"

#include "core/LetterText.h"
#include "core/Mail.h"
#include "core/Outbox.h"

using namespace keepsakes::mail;

namespace
{
    Outgoing To(const char* a_name, Purpose a_purpose, std::int32_t a_gold = 0)
    {
        Outgoing o;
        o.to = "Skyrim.esm|0x13BAB";
        o.toName = a_name;
        o.toHold = "Whiterun";
        o.purpose = a_purpose;
        o.text = "Thank you for the sweetroll. It was the best I've had.";
        o.gold = a_gold;
        return o;
    }
}

TEST("outbox: days on the road by distance, and the postage")
{
    CHECK(DeliveryDays("Whiterun", "Whiterun") == 1.0);
    CHECK(DeliveryDays("Whiterun", "Rift") == 2.0);      // neighbours
    CHECK(DeliveryDays("Rift", "Whiterun") == 2.0);      // either way round
    CHECK(DeliveryDays("Haafingar", "Rift") == 3.0);     // across Skyrim
    CHECK(DeliveryDays("Falkreath", "Haafingar") == 3.0);  // no shared border
    CHECK(DeliveryDays("", "Rift") == 2.0);              // not known: the middle
    CHECK(Postage(1.0) == 5 && Postage(3.0) == 15);
}

TEST("outbox: a letter is on the road until its day, then settled once")
{
    Outbox box;
    const auto id = box.Send(To("Ysolda", Purpose::Thank), 10.0, 2.0);
    CHECK(box.OnTheirWay() == 1);
    CHECK(box.Due(11.9).empty());
    const auto due = box.Due(12.0);
    CHECK(due.size() == 1 && due.front()->id == id && due.front()->arrives == 12.0);
    box.Settle(id, Outgoing::State::Delivered, 12.0);
    CHECK(box.Due(13.0).empty() && box.OnTheirWay() == 0);
    box.Settle(id, Outgoing::State::Returned, 13.0);  // settled once: a delivered letter can't come back
    CHECK(box.Find(id)->state == Outgoing::State::Delivered && box.Find(id)->settled == 12.0);
}

TEST("outbox: a letter is a kindness, never a way to marry or befriend everyone")
{
    CHECK(RankAfter(Purpose::KeepInTouch, 0, 0) == std::optional<std::int32_t>(1));  // an acquaintance becomes a friend
    CHECK(!RankAfter(Purpose::KeepInTouch, 1, 0));                                    // a friend stays a friend
    CHECK(!RankAfter(Purpose::Thank, 3, 0));                                          // never past friend
    CHECK(!RankAfter(Purpose::Thank, -2, 0));                                         // thanks don't mend a grudge
    CHECK(RankAfter(Purpose::Apologise, -3, 0) == std::optional<std::int32_t>(0));    // an apology does
    CHECK(!RankAfter(Purpose::Apologise, 0, 0));                                      // and makes no friends
    CHECK(!RankAfter(Purpose::Gift, 0, 20));                                          // a token gift is thanked, not loved
    CHECK(RankAfter(Purpose::Gift, 0, 50) == std::optional<std::int32_t>(1));
}

TEST("outbox: what's needed to write, and the player's words as kept")
{
    WriteCheck c;
    CHECK(!CannotSend(c, 0).empty());  // no quill, ink or paper
    c.quill = c.inkwell = true;
    CHECK(!CannotSend(c, 0).empty());  // still no paper
    c.paper = 1;
    c.gold = 10;
    CHECK(CannotSend(c, 10).empty());
    CHECK(CannotSend(c, 11) == "You don't have enough gold for that.");
    c.onTheirWay = kMaxOnTheirWay;
    CHECK(CannotSend(c, 0) == "Too many of your letters are still on the road.");
    CHECK(CleanText("   Hello there.  \n") == "Hello there.");
    CHECK(CleanText(std::string(900, 'a')).size() == kMaxText);
    // cut on a whole character: 700 two-byte characters keep 600 characters, 1200 bytes
    std::string accents;
    for (int i = 0; i < 700; ++i) accents += "\xc3\xa9";
    CHECK(CleanText(accents).size() == 2 * kMaxText);
    CHECK(FirstWords("Thank you for the sweetroll. It was the best.") == "Thank you for the sweetroll.");
    CHECK(FirstWords(std::string(120, 'b')).size() == 83);  // 80 characters and "..."
    CHECK(PurposeOf("gift") == std::optional<Purpose>(Purpose::Gift) && !PurposeOf("marry"));
}

TEST("outbox: letters round-trip and refuse a newer version")
{
    Outbox box;
    const auto id = box.Send(To("Ysolda", Purpose::Gift, 100), 10.0, 3.0);
    box.Send(To("Lydia", Purpose::KeepInTouch), 11.0, 1.0);
    box.Settle(id, Outgoing::State::Returned, 13.0);
    Outbox back;
    CHECK(back.Read(box.Write(), Outbox::kVersion));
    const auto* a = back.Find(id);
    CHECK(a && a->purpose == Purpose::Gift && a->gold == 100 && a->toName == "Ysolda" && a->state == Outgoing::State::Returned && a->settled == 13.0);
    CHECK(a && a->text == "Thank you for the sweetroll. It was the best I've had." && a->toHold == "Whiterun" && a->arrives == 13.0);
    CHECK(back.Send(To("Mjoll", Purpose::Thank), 14.0, 2.0) == 3);
    CHECK(!back.Read(box.Write(), Outbox::kVersion + 1));
    back.Clear();  // another save loads
    CHECK(back.All().empty() && back.OnTheirWay() == 0);
}

TEST("outbox: an answer arrives whatever the limits, and doesn't use them up")
{
    Mail m;
    Letter news;
    news.trigger = Trigger::Milestone;
    news.key = "milestone:x";
    Letter reply;
    reply.trigger = Trigger::ReplyThank;
    reply.key = "reply:1";
    reply.fromName = "Ysolda";
    auto* n = m.Queue(news, 1.0);
    m.MarkSent(n->id, 0, 1.0);  // today's one letter
    CHECK(m.Queue(reply, 1.0));
    auto* next = m.Next(1.5, { 1, 3 });
    CHECK(next && next->trigger == Trigger::ReplyThank);  // the limit is reached, but an answer still comes
    m.MarkSent(next->id, 1, 1.5);
    CHECK(m.SentSince(0.0) == 1);  // and it didn't count
    CHECK(IsAnswer(Trigger::Returned) && !IsAnswer(Trigger::Married));
}

TEST("outbox: the answers in every voice and language, quoting only when there's something to quote")
{
    Letter l;
    l.trigger = Trigger::ReplyKeepInTouch;
    l.voice = Voice::Warm;
    l.fromName = "Ysolda";
    l.variant = 1;
    l.extra = "Thank you for the sweetroll.";
    CHECK(Compose(l, "en", "Dovahkiin").body.find("You wrote, \"Thank you for the sweetroll.\"") != std::string::npos);
    l.extra.clear();
    CHECK(Compose(l, "en", "x").body.find("{4}") == std::string::npos);  // nothing to quote: the other version
    CHECK(Compose(l, "en", "x").body.find("You wrote") == std::string::npos);
    for (const auto trigger : { Trigger::ReplyKeepInTouch, Trigger::ReplyThank, Trigger::ReplyApology, Trigger::ReplyGift, Trigger::Returned })
        for (const auto voice : { Voice::Warm, Voice::Formal, Voice::Rough })
            for (const auto language : { "en", "fr", "de", "it", "es", "pl", "tr", "zh-CN", "ja", "ko" }) {
                Letter a;
                a.trigger = trigger;
                a.voice = voice;
                a.fromName = "Ysolda";
                a.subject = "Lydia";
                a.extra = trigger == Trigger::ReplyGift ? "100" : "";
                const auto text = Compose(a, language, "x");
                CHECK(!text.body.empty() && text.body.find('{') == std::string::npos);
                CHECK(!StoryLine(a, language).empty());
            }
    Letter back;
    back.trigger = Trigger::Returned;
    back.voice = Voice::Formal;
    back.fromName = "The courier";
    back.subject = "Lydia";
    CHECK(Compose(back, "en", "x").body.starts_with("Your letter to Lydia couldn't be delivered"));
    CHECK(StoryLine(back, "en") == "My letter to Lydia came back undelivered.");
}
