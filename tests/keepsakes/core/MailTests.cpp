#include "Harness.h"

#include "core/CoSave.h"
#include "core/Mail.h"

using namespace keepsakes::mail;

namespace
{
    Letter L(Trigger a_trigger, const char* a_key)
    {
        Letter l;
        l.trigger = a_trigger;
        l.key = a_key;
        l.fromName = "Ysolda";
        return l;
    }
}

TEST("mail: the same news is written once")
{
    Mail m;
    CHECK(m.Queue(L(Trigger::Married, "married:x"), 1.0));
    CHECK(!m.Queue(L(Trigger::Married, "married:x"), 1.5));
    CHECK(m.Queue(L(Trigger::Married, "married:y"), 1.5));
    CHECK(m.Waiting() == 2);
}

TEST("mail: one a day and three a week, the most important waiting first")
{
    Mail   m;
    Limits limits;  // 1 and 3
    m.Queue(L(Trigger::FriendRankRose, "a"), 1.0);
    m.Queue(L(Trigger::Milestone, "b"), 1.1);
    m.Queue(L(Trigger::KilledKin, "c"), 1.2);
    m.Queue(L(Trigger::Milestone, "d"), 1.3);
    auto* n = m.Next(2.0, limits);
    CHECK(n && n->key == "c");  // a death first
    m.MarkSent(n->id, 0, 2.0);
    CHECK(!m.Next(2.5, limits));  // one a day
    n = m.Next(3.0, limits);
    CHECK(n && n->key == "b");  // then the older of the two milestones
    m.MarkSent(n->id, 1, 3.0);
    n = m.Next(4.0, limits);
    CHECK(n && n->key == "d");
    m.MarkSent(n->id, 2, 4.0);
    CHECK(!m.Next(5.0, limits));  // three this week already
    CHECK(m.Next(9.1, limits));   // a week after the first
    limits.perDay = 2;
    limits.perWeek = 5;
    CHECK(m.Next(5.0, limits));
}

TEST("mail: stale news and a crowded queue are dropped, the least important first")
{
    Mail m;
    m.Queue(L(Trigger::FriendRankRose, "old"), 1.0);
    CHECK(m.Next(70.0, {}) == nullptr || m.dropped.size() == 1);
    CHECK(!m.Find(1));
    for (int i = 0; i < 20; ++i) m.Queue(L(Trigger::LongAway, ("m" + std::to_string(i)).c_str()), 80.0);
    m.Queue(L(Trigger::FriendRankRose, "least"), 80.0);
    CHECK(m.Waiting() == Mail::kMaxWaiting && m.dropped.size() == 1 && m.dropped[0].key == "least");
    m.Queue(L(Trigger::KilledKin, "most"), 80.0);
    CHECK(m.Waiting() == Mail::kMaxWaiting && m.dropped.size() == 1 && m.dropped[0].trigger == Trigger::LongAway);
}

TEST("mail: a letter with the player's gold in it never goes stale or gives way (DHUB-246)")
{
    // a letter that came back with a gift: every letter book still sealed in the pack past the sixty days
    Mail m;
    auto back = L(Trigger::Returned, "returned:1");
    back.gold = 1000;
    CHECK(m.Queue(back, 1.0));
    CHECK(m.Arrivals(70.0, {}).size() == 1);
    auto* n = m.Next(70.0, {});
    CHECK(n && n->key == "returned:1" && m.dropped.empty());
    // a crowded queue of letters as important and newer: the gold letter (the oldest) isn't the one that goes
    for (int i = 0; i < 25; ++i) m.Queue(L(Trigger::Returned, ("r" + std::to_string(i)).c_str()), 70.0);
    CHECK(m.Waiting() == Mail::kMaxWaiting && m.Find(1) && m.Find(1)->gold == 1000);
    // and when every letter waiting carries gold, none is dropped
    Mail full;
    for (int i = 0; i < 22; ++i) {
        auto g = L(Trigger::Returned, ("g" + std::to_string(i)).c_str());
        g.gold = 5;
        CHECK(full.Queue(g, 1.0));
        CHECK(full.dropped.empty());
    }
    CHECK(full.Waiting() == 22);
}

TEST("mail: news of what the player just did skips a full queue and the limits (DKS-33)")
{
    // the playthrough of 16 Nov: twenty letters waiting and the week's three already sent, then a home bought
    Mail   m;
    Limits limits;  // 1 and 3
    for (int i = 0; i < 3; ++i) {
        auto* s = m.Queue(L(Trigger::Milestone, ("sent" + std::to_string(i)).c_str()), 1.0);
        m.MarkSent(s->id, i, 2.0 + i);
    }
    for (int i = 0; i < 20; ++i) m.Queue(L(Trigger::Milestone, ("w" + std::to_string(i)).c_str()), 4.0);
    CHECK(!m.Next(4.5, limits));  // the week is used up
    CHECK(m.Queue(L(Trigger::BoughtHome, "home:breezehome"), 4.5));
    CHECK(m.dropped.size() == 1 && m.dropped[0].trigger == Trigger::Milestone);  // a milestone gives way, not the home
    auto* n = m.Next(4.5, limits);
    CHECK(n && n->key == "home:breezehome");  // with the next delivery
    m.MarkSent(n->id, 3, 4.5);
    m.Queue(L(Trigger::BoughtHome, "home:tundra"), 4.6);
    m.Queue(L(Trigger::Thane, "thane:Whiterun"), 4.6);
    m.Queue(L(Trigger::KilledKin, "kin"), 4.6);
    n = m.Next(4.6, limits);
    CHECK(n && n->key == "thane:Whiterun");  // news of the player first, then by importance
    m.MarkSent(n->id, 4, 4.6);
    n = m.Next(4.6, limits);
    CHECK(n && n->key == "home:tundra");
    m.MarkSent(n->id, 5, 4.6);
    CHECK(!m.Next(4.6, limits));    // the death in the family keeps to the limits
    CHECK(m.SentSince(0.0) == 3);   // and the home and the title didn't use them up
    CHECK(IsPrompt(Trigger::Married) && IsPrompt(Trigger::Adopted) && !IsPrompt(Trigger::Milestone) && !IsPrompt(Trigger::KilledKin));
}

TEST("mail: each waiting letter says when it should arrive (DKS-33)")
{
    Mail   m;
    Limits limits;  // 1 and 3
    auto*  s = m.Queue(L(Trigger::Milestone, "sent"), 1.0);
    m.MarkSent(s->id, 0, 10.0);
    const auto a = m.Queue(L(Trigger::Milestone, "a"), 10.0)->id;
    const auto b = m.Queue(L(Trigger::FriendRankRose, "b"), 10.0)->id;
    const auto c = m.Queue(L(Trigger::FriendRankRose, "c"), 10.0)->id;
    const auto h = m.Queue(L(Trigger::BoughtHome, "home"), 10.2)->id;
    auto w = m.Queue(L(Trigger::Warranty, "warranty"), 10.0);
    w->after = 17.0;
    const auto wid = w->id;
    const auto arrivals = m.Arrivals(10.5, limits);
    auto days = [&](std::uint32_t id) {
        for (const auto& x : arrivals)
            if (x.id == id) return x.days;
        return -1.0;
    };
    CHECK(days(h) == 0.0);                          // the next delivery
    CHECK(days(a) >= 0.5 && days(a) < 0.6);         // a day after the last one sent (10.0 + 1), to the hour
    CHECK(days(b) >= 1.5 && days(b) < 1.7);         // a day later, the week's third
    CHECK(days(c) >= 6.5 && days(c) < 6.6);         // when the week lets one more through (17.0)
    CHECK(days(wid) >= 7.5 && days(wid) < 7.7);     // its day is 17.0, then a day after the last
    CHECK(arrivals.size() == 5);
    // nothing is changed by asking
    CHECK(m.Waiting() == 5 && m.SentSince(0.0) == 1);
}

TEST("mail: a waiting letter that would go stale first has no arrival")
{
    Mail   m;
    Limits limits{ 1, 1 };
    for (int i = 0; i < 12; ++i) m.Queue(L(Trigger::Milestone, ("w" + std::to_string(i)).c_str()), 1.0);
    const auto arrivals = m.Arrivals(1.0, limits);
    CHECK(arrivals.size() == 9);  // a week each (to the hour): days 0, 7, ... 56; the tenth would wait past 60 days
    CHECK(arrivals.back().days >= 56.0 && arrivals.back().days < 56.5);
}

TEST("mail: books are reused only once read and out of the pack")
{
    Mail m;
    for (int i = 0; i < 3; ++i) {
        auto* l = m.Queue(L(Trigger::Married, ("k" + std::to_string(i)).c_str()), 1.0);
        m.MarkSent(l->id, static_cast<std::uint32_t>(i), 2.0 + i);
    }
    CHECK(!m.FreeBook(3, { 0, 1, 2 }));   // all three sealed
    CHECK(m.MarkRead(2, 6.0));             // book 1's letter read
    CHECK(!m.MarkRead(2, 7.0));            // only the first reading counts
    CHECK(m.FreeBook(3, { 0, 1, 2 }) == 1u);  // read, still in the pack: the oldest read one, given back
    CHECK(m.FreeBook(3, { 0, 2 }) == 1u);
    CHECK(m.FreeBook(4, { 0, 1, 2 }) == 3u);  // a book never used first
    CHECK(m.ForBook(1) && m.ForBook(1)->id == 2);
}

TEST("mail: letters round-trip and refuse a newer version")
{
    Mail m;
    auto l = L(Trigger::KilledKin, "kin:1");
    l.voice = Voice::Threat;
    l.variant = 1;
    l.from = "Skyrim.esm|0x13BBF";
    l.subject = "Nazeem";
    l.place = "Whiterun";
    l.extra = "Do you get to the Cloud District very often?";
    l.gold = 50;
    auto* q = m.Queue(l, 3.0);
    m.MarkSent(q->id, 7, 4.0);
    Mail back;
    CHECK(back.Read(m.Write(), Mail::kVersion));
    const auto* b = back.Find(1);
    CHECK(b && b->trigger == Trigger::KilledKin && b->voice == Voice::Threat && b->variant == 1 && b->gold == 50 && b->book == 7);
    CHECK(b && b->extra == "Do you get to the Cloud District very often?" && b->sent == 4.0 && b->read < 0);
    CHECK(back.Queue(L(Trigger::Thane, "t"), 5.0)->id == 2);
    CHECK(!back.Read(m.Write(), Mail::kVersion + 1));
}

TEST("mail: a horse sale is read from DovahStable's story event, and nothing else is")
{
    const auto sale = HorseSaleOf("stable", "acquired", "horse:41:bought:Skyrim.esm|0x1A6A3");
    CHECK(sale && sale->horse == "41" && sale->seller == "Skyrim.esm|0x1A6A3");
    CHECK(HorseSaleOf("stable", "joined", "horse:41:bought:Skyrim.esm|0x1A6A3").has_value());
    const auto noSeller = HorseSaleOf("stable", "acquired", "horse:41:bought");
    CHECK(noSeller && noSeller->horse == "41" && noSeller->seller.empty());
    CHECK(!HorseSaleOf("minipets", "acquired", "horse:41:bought:Skyrim.esm|0x1A6A3").has_value());  // another module's key
    CHECK(!HorseSaleOf("stable", "lost", "horse:41:bought:Skyrim.esm|0x1A6A3").has_value());        // sold, not bought
    CHECK(!HorseSaleOf("stable", "acquired", "horse:41:tamed").has_value());
    CHECK(!HorseSaleOf("stable", "acquired", "horse:41:boughtback").has_value());
    CHECK(!HorseSaleOf("stable", "acquired", "horse::bought").has_value());
    // a seller that isn't a FormKey is no seller
    CHECK(HorseSaleOf("stable", "acquired", "horse:41:bought:Skulvar")->seller.empty());
}

TEST("mail: the warranty letter waits a week, once a playthrough unless every horse is asked for")
{
    Mail m;
    const auto first = *HorseSaleOf("stable", "acquired", "horse:41:bought:Skyrim.esm|0x1A6A3");
    const auto second = *HorseSaleOf("stable", "acquired", "horse:42:bought:Skyrim.esm|0x1A6A3");
    auto       w = L(Trigger::Warranty, "");
    w.key = WarrantyKey(first, false);
    w.after = 10.0 + kWarrantyDays;
    CHECK(m.Queue(w, 10.0));
    CHECK(!m.Next(16.9, {}));       // not before the seventh day
    CHECK(m.Next(17.0, {}) && m.Next(17.0, {})->trigger == Trigger::Warranty);
    w.key = WarrantyKey(second, false);
    CHECK(!m.Queue(w, 12.0));       // once a playthrough: the second horse is the same news
    CHECK(WarrantyKey(first, true) != WarrantyKey(second, true));
    w.key = WarrantyKey(second, true);
    CHECK(m.Queue(w, 12.0));        // the setting: one for every horse
    // a joke waits behind real news on the day it's due
    CHECK(m.Queue(L(Trigger::Milestone, "milestone:x"), 17.0));
    CHECK(m.Next(17.0, {})->trigger == Trigger::Milestone);
}

TEST("mail: an older record (version 1, no waiting day) still reads")
{
    keepsakes::cosave::Writer w;
    w.U32(2);  // next id
    w.U32(1);  // one letter
    w.U32(1);
    w.U8(static_cast<std::uint8_t>(Trigger::Thane));
    w.U8(static_cast<std::uint8_t>(Voice::Formal));
    w.U32(0);
    for (const char* s : { "", "The Jarl of Whiterun", "", "Whiterun", "", "thane:Whiterun" }) w.Str(s);
    w.U32(0);
    w.F64(3.0);
    w.F64(-1.0);
    w.F64(-1.0);
    w.U32(Letter::kNoBook);
    Mail m;
    CHECK(m.Read(w.Bytes(), 1));
    CHECK(m.All().size() == 1 && m.All().front().after == 0.0 && m.Next(3.0, {}));
    // and a version-2 record keeps the waiting day
    auto l = L(Trigger::Warranty, "warranty");
    l.after = 20.0;
    Mail a;
    a.Queue(l, 13.0);
    Mail b;
    CHECK(b.Read(a.Write(), Mail::kVersion) && b.All().front().after == 20.0 && b.All().front().trigger == Trigger::Warranty);
}

TEST("mail: Nazeem writes once a playthrough, whichever rise comes first, and his voice is kept")
{
    Mail m;
    auto n = L(Trigger::Nazeem, std::string(kNazeemKey).c_str());
    n.voice = Voice::Snob;
    n.from = std::string(kNazeem);
    CHECK(m.Queue(n, 5.0));    // Breezehome bought
    CHECK(!m.Queue(n, 30.0));  // Thane of Whiterun later: the same news
    Mail back;
    CHECK(back.Read(m.Write(), Mail::kVersion));
    CHECK(back.All().size() == 1 && back.All().front().voice == Voice::Snob && back.All().front().trigger == Trigger::Nazeem);
    CHECK(Priority(Trigger::Nazeem) < Priority(Trigger::Thane));
}

TEST("mail: Belethor's advert comes once a playthrough, and its voice is kept")
{
    Mail m;
    auto b = L(Trigger::Belethor, std::string(kBelethorKey).c_str());
    b.voice = Voice::Merchant;
    b.from = std::string(kBelethor);
    CHECK(m.Queue(b, 2.0));    // the first trade
    CHECK(!m.Queue(b, 9.0));   // every trade after: nothing
    Mail back;
    CHECK(back.Read(m.Write(), Mail::kVersion) && back.All().front().voice == Voice::Merchant && back.All().front().trigger == Trigger::Belethor);
}

TEST("mail: a letter the player carries unread is in the pack, however it came (DKS-33, the 16 Nov playthrough)")
{
    // the save in playthrough-logs/2026-11-16_2124: Breezehome and Tundra Homestead bought from Whiterun's steward
    // and both letters sent before that session. The log reads the Breezehome one at 19:00 from book 2 (form 0x812);
    // the Tundra one is the other steward's book, here book 1, never read. The Hjertesten letter went to the courier
    // in book 3 at 19:02 and wasn't read either. 20 more waited in the queue.
    Mail m;
    auto steward = [](const char* a_key) {
        Letter l = L(Trigger::BoughtHome, a_key);
        l.fromName = "The steward of Whiterun";
        return l;
    };
    // ids, not pointers: queuing moves the letters
    const auto breezehome = m.Queue(steward("home:Skyrim.esm|0x165A7"), 1.0)->id;
    m.MarkSent(breezehome, 2, 1.1);
    const auto tundra = m.Queue(steward("home:cceejsse001-hstead.esm|0xF1E"), 1.0)->id;
    m.MarkSent(tundra, 1, 1.1);
    const auto hall = m.Queue(L(Trigger::BoughtHome, "home:dt_hjertesten hall.esp|0x197DF8"), 2.0)->id;
    m.MarkSent(hall, 3, 2.1);
    const auto waiting = m.Queue(L(Trigger::Milestone, "milestone:life:milestone:Wanderer:2"), 2.0)->id;
    m.MarkRead(breezehome, 3.0);
    auto where = [&](std::uint32_t a_id, const std::vector<std::uint32_t>& a_pack) { return Where(*m.Find(a_id), a_pack); };

    // what the player's inventory holds: both of the steward's books (one read, one not); the courier still has book 3
    const std::vector<std::uint32_t> pack{ 2, 1 };
    CHECK(where(tundra, pack) == Whereabouts::InPack);  // never "on its way" while the player carries it
    CHECK(where(breezehome, pack) == Whereabouts::Read);
    CHECK(where(hall, pack) == Whereabouts::Away);       // with the courier, or a mailbox: not in the pack
    CHECK(where(waiting, pack) == Whereabouts::Waiting); // only a letter still queued is nowhere in the world
    // the moment the courier (or Skald's Mail's mailbox, or anything else) puts book 3 in the pack, it's in the pack
    CHECK(where(hall, { 2, 1, 3 }) == Whereabouts::InPack);
    // and a letter whose book was put down again is away, not on its way
    CHECK(where(tundra, { 2 }) == Whereabouts::Away);
}
