#include "Harness.h"

#include <string>
#include <vector>

#include "core/CoSave.h"
#include "core/LetterText.h"
#include "core/Mail.h"
#include "core/Outbox.h"

using namespace keepsakes;
using namespace keepsakes::mail;

// DKS-24: letters as a correspondence. Sealed letters (sent with the courier since DKS-70), the desk, invitations and their visits,
// and answers that pick up what the player wrote.

namespace
{
    const std::vector<std::string> kPeople{ "Ysolda", "Ralof", "Carlotta Valentia", "\xE3\x83\xA9\xE3\x83\xAD\xE3\x83\x95" };  // the last: Ralof in Japanese
    const std::vector<std::string> kPlaces{ "Whiterun Hold", "The Rift", "Haafingar" };

    Outgoing Mine(Purpose a_purpose = Purpose::KeepInTouch)
    {
        Outgoing o;
        o.to = "Skyrim.esm|0x13BAB";
        o.toName = "Ysolda";
        o.toHold = "Whiterun";
        o.purpose = a_purpose;
        o.text = "Thinking of you. Will you come to Breezehome soon?";
        return o;
    }
}

TEST("correspondence: an answer picks up a question first, then a name, then a place")
{
    auto a = ReadAbout("Thinking of you. Will you come to Breezehome soon? Ralof says hello.", kPeople, kPlaces, "Ysolda");
    CHECK(a.topic == Topic::Question);
    CHECK(a.what == "Will you come to Breezehome soon?");
    a = ReadAbout("I saw ralof at the market today.", kPeople, kPlaces, "Ysolda");
    CHECK(a.topic == Topic::Person && a.what == "Ralof");
    a = ReadAbout("I wrote this from Haafingar.", kPeople, kPlaces, "Ysolda");
    CHECK(a.topic == Topic::Place && a.what == "Haafingar");
    // a place without its "The" or "Hold", as the player would write it
    a = ReadAbout("The road through the rift was long.", kPeople, kPlaces, "Ysolda");
    CHECK(a.topic == Topic::Place && a.what == "The Rift");  // written in full: the full name
    a = ReadAbout("Back from Rift at last.", kPeople, kPlaces, "Ysolda");
    CHECK(a.topic == Topic::Place && a.what == "Rift");
    a = ReadAbout("Whiterun is lovely in Last Seed.", kPeople, kPlaces, "Ysolda");
    CHECK(a.topic == Topic::Place && a.what == "Whiterun");
}

TEST("correspondence: whole words only, never the writer's own name, and names in any script")
{
    CHECK(ReadAbout("Riften smells of fish.", kPeople, kPlaces, "Ysolda").topic == Topic::None);  // not "Rift"
    CHECK(ReadAbout("Ralofsson is a name I made up.", kPeople, kPlaces, "Ysolda").topic == Topic::None);
    CHECK(ReadAbout("Ysolda, I miss you.", kPeople, kPlaces, "Ysolda").topic == Topic::None);  // writing to her
    const auto j = ReadAbout("\xE3\x83\xA9\xE3\x83\xAD\xE3\x83\x95\xE3\x81\xAB\xE3\x82\x88\xE3\x82\x8D\xE3\x81\x97\xE3\x81\x8F", kPeople, kPlaces, "Ysolda");
    CHECK(j.topic == Topic::Person && j.what == kPeople[3]);
    CHECK(ReadAbout("", kPeople, kPlaces, "Ysolda").topic == Topic::None);
    CHECK(ReadAbout("?", kPeople, kPlaces, "Ysolda").topic == Topic::None);  // no question in a lone mark
    const std::string longQuestion = "Why " + std::string(100, 'a') + "?";
    CHECK(ReadAbout(longQuestion, kPeople, kPlaces, "Ysolda").topic == Topic::None);  // too long to quote
}

TEST("correspondence: the answer shows it read the letter")
{
    keepsakes::mail::Letter l;
    l.trigger = Trigger::ReplyKeepInTouch;
    l.voice = Voice::Warm;
    l.fromName = "Ysolda";
    l.about = { Topic::Question, "Will you come to Breezehome soon?" };
    const auto text = Compose(l, "en", "Dovahkiin");
    CHECK(text.body.find("You asked, \"Will you come to Breezehome soon?\"") != std::string::npos);
    CHECK(About(l, "en") == "You asked, \"Will you come to Breezehome soon?\" I've thought about it, and I'd rather answer you face to face. Come and see me.");
    l.voice = Voice::Formal;
    l.about = { Topic::Person, "Ralof" };
    CHECK(Compose(l, "en", "Dovahkiin").body.ends_with("Please pass my respects to Ralof."));
    l.about = {};
    CHECK(About(l, "en").empty());
    // only answers: a letter that isn't one never quotes the player
    l.trigger = Trigger::Married;
    l.about = { Topic::Place, "Rift" };
    CHECK(Compose(l, "en", "Dovahkiin").body.find("Rift") == std::string::npos);
}

TEST("correspondence: invitations are answered yes or no, and a missed visit is a letter")
{
    CHECK(Accepts(0) && Accepts(1) && Accepts(4));
    CHECK(!Accepts(-1));
    keepsakes::mail::Letter l;
    l.trigger = Trigger::ReplyInvite;
    l.voice = Voice::Warm;
    l.fromName = "Ysolda";
    l.place = "Breezehome";
    l.extra = "17th of Last Seed";
    CHECK(Compose(l, "en", "D").body == "I'd be glad to come. I'll be at Breezehome on the 17th of Last Seed. Keep a seat by the fire for me.");
    l.trigger = Trigger::ReplyInviteDeclined;
    l.voice = Voice::Rough;  // no rough decline: the formal one
    CHECK(Compose(l, "en", "D").body == "I thank you for the invitation to Breezehome, but I must decline.");
    l.trigger = Trigger::MissedVisit;
    l.voice = Voice::Formal;
    CHECK(Compose(l, "en", "D").body.find("found nobody at home") != std::string::npos);
    CHECK(StoryLine(l, "en") == "Ysolda came to visit, but I wasn't home.");
    for (const auto t : { Trigger::ReplyInvite, Trigger::ReplyInviteDeclined, Trigger::MissedVisit }) CHECK(IsAnswer(t));
    CHECK(RankAfter(Purpose::Invite, 0, 0) == std::nullopt);  // the visit does it, not the letter
    CHECK(PurposeOf("invite") == Purpose::Invite);
}

TEST("correspondence: a visit arrives on its day when the player is home, stays six hours, or is missed")
{
    Outgoing o = Mine(Purpose::Invite);
    o.home = "Skyrim.esm|0x165A7;Skyrim.esm|0x165A8";
    o.visit = Outgoing::Visit::Accepted;
    o.visitDay = 10.0;
    CHECK(IsHome(o, "Skyrim.esm|0x165A8"));
    CHECK(!IsHome(o, "Skyrim.esm|0x165A"));
    CHECK(!IsHome(o, ""));
    CHECK(NextVisitStep(o, 9.9, true) == VisitStep::Wait);    // not yet
    CHECK(NextVisitStep(o, 10.5, false) == VisitStep::Wait);  // nobody home, but the window is open
    CHECK(NextVisitStep(o, 10.5, true) == VisitStep::Arrive);
    CHECK(NextVisitStep(o, 12.0, true) == VisitStep::Miss);   // two days on: missed
    o.visit = Outgoing::Visit::Arrived;
    o.arrived = 10.5;
    CHECK(NextVisitStep(o, 10.6, true) == VisitStep::Wait);
    CHECK(NextVisitStep(o, 10.6, false) == VisitStep::Leave);  // the player left
    CHECK(NextVisitStep(o, 10.76, true) == VisitStep::Leave);  // six hours
    o.visit = Outgoing::Visit::Over;
    CHECK(NextVisitStep(o, 11.0, true) == VisitStep::Wait);
}

TEST("correspondence: a letter is sealed in a book, then posted onto the road")
{
    Outbox box;
    CHECK(box.FreeBook() == 0u);
    const auto a = box.Seal(Mine(), 5.0, 2.0, 0);
    CHECK(box.FreeBook() == 1u);
    const auto b = box.Seal(Mine(Purpose::Thank), 5.0, 1.0, 1);
    CHECK(box.OnTheirWay() == 2);  // sealed letters count against the eight
    CHECK(box.Sealed().size() == 2);
    CHECK(box.ForBook(1)->id == b);
    CHECK(box.Due(100.0).empty());  // a sealed letter never arrives on its own
    CHECK(box.Find(a)->state == Outgoing::State::Sealed && box.Find(a)->arrives < 0);
    CHECK(box.Post(a, 6.0));
    CHECK(!box.Post(a, 6.0));  // once
    CHECK(box.Find(a)->state == Outgoing::State::OnItsWay && box.Find(a)->arrives == 8.0 && box.Find(a)->posted == 6.0);
    CHECK(box.Find(a)->book == Outgoing::kNoBook);
    CHECK(box.FreeBook() == 0u);  // its book is free again
    CHECK(box.ForBook(0) == nullptr);
    CHECK(box.Due(8.0).size() == 1);
    for (std::uint32_t i = 2; i < kSealedBooks; ++i) box.Seal(Mine(), 5.0, 1.0, i);
    box.Seal(Mine(), 5.0, 1.0, 0);
    CHECK(!box.FreeBook().has_value());
}

TEST("correspondence: a sealed letter's page is the player's own words, as text")
{
    Outbox box;
    auto   o = Mine();
    o.text = "Meet me at <b>dawn</b> & bring bread.";
    const auto id = box.Seal(o, 1.0, 1.0, 3);
    const auto page = SealedPage(box.Find(id), "en", "Dovahkiin");
    CHECK(page.find("To Ysolda,") != std::string::npos);
    CHECK(page.find("&lt;b&gt;dawn&lt;/b&gt; &amp; bring bread.") != std::string::npos);
    CHECK(page.find("Dovahkiin") != std::string::npos);
    box.Post(id, 2.0);
    CHECK(SealedPage(box.Find(id), "en", "Dovahkiin") == "<p align='center'>~</p>");  // posted: the book is blank
    CHECK(SealedPage(nullptr, "en", "Dovahkiin") == "<p align='center'>~</p>");
}

TEST("correspondence: a desk stands for the player's own quill and inkwell, never for paper")
{
    WriteCheck c;
    c.paper = 1;
    c.gold = 100;
    CHECK(!CannotSend(c, 0).empty());  // nothing to write with
    c.desk = true;
    CHECK(CannotSend(c, 0).empty());
    c.paper = 0;
    CHECK(CannotSend(c, 0) == "You need a roll of paper, and a desk with an inkwell or a quill and an inkwell of your own.");
}

TEST("correspondence: the records round-trip, and older saves still read")
{
    Outbox box;
    auto   inv = Mine(Purpose::Invite);
    inv.home = "Skyrim.esm|0x165A7";
    inv.homeName = "Breezehome";
    const auto id = box.Seal(inv, 3.0, 2.0, 4);
    box.Find(id)->visit = Outgoing::Visit::Accepted;
    box.Find(id)->visitDay = 9.0;
    Outbox back;
    CHECK(back.Read(box.Write(), Outbox::kVersion));
    const auto* r = back.Find(id);
    CHECK(r && r->purpose == Purpose::Invite && r->state == Outgoing::State::Sealed && r->book == 4 && r->days == 2.0);
    CHECK(r->home == "Skyrim.esm|0x165A7" && r->homeName == "Breezehome" && r->visit == Outgoing::Visit::Accepted && r->visitDay == 9.0);

    // an OUTB record from 0.1.10/0.1.11 (version 1): one letter on its way
    cosave::Writer v1;
    v1.U32(2);
    v1.U32(1);
    v1.U32(1);
    v1.U8(static_cast<std::uint8_t>(Purpose::Thank));
    v1.Str("Skyrim.esm|0x13BAB");
    v1.Str("Ysolda");
    v1.Str("Whiterun");
    v1.Str("Thank you.");
    v1.U32(0);
    v1.F64(1.0);
    v1.F64(2.0);
    v1.F64(-1.0);
    v1.U8(static_cast<std::uint8_t>(Outgoing::State::OnItsWay));
    Outbox old;
    CHECK(old.Read(v1.Bytes(), 1));
    CHECK(old.Find(1) && old.Find(1)->state == Outgoing::State::OnItsWay && old.Find(1)->visit == Outgoing::Visit::None);
    CHECK(old.Find(1)->book == Outgoing::kNoBook);

    // MAIL: version 3 keeps what an answer is about; a version 2 record still reads
    Mail m;
    keepsakes::mail::Letter l;
    l.trigger = Trigger::ReplyInvite;
    l.key = "reply:1";
    l.about = { Topic::Person, "Ralof" };
    m.Queue(l, 1.0);
    Mail mb;
    CHECK(mb.Read(m.Write(), Mail::kVersion));
    CHECK(mb.All().size() == 1 && mb.All()[0].about.topic == Topic::Person && mb.All()[0].about.what == "Ralof");
    CHECK(mb.All()[0].trigger == Trigger::ReplyInvite);
    auto bytes = m.Write();
    bytes.resize(bytes.size() - (1 + 4 + 5));  // version 2 had no topic and no "Ralof"
    Mail m2;
    CHECK(m2.Read(bytes, 2));
    CHECK(m2.All().size() == 1 && m2.All()[0].about.topic == Topic::None);
}

TEST("correspondence: a sealed letter can be torn up, freeing its book and its place among the eight")
{
    Outbox box;
    auto   gift = Mine(Purpose::Gift);
    gift.gold = 50;
    const auto id = box.Seal(gift, 2.0, 2.0, 0);
    const auto other = box.Seal(Mine(), 2.0, 1.0, 1);
    CHECK(box.OnTheirWay() == 2);
    const auto torn = box.Tear(id);
    CHECK(torn && torn->gold == 50 && torn->days == 2.0 && torn->toName == "Ysolda");  // what to give back
    CHECK(box.Find(id) == nullptr);
    CHECK(box.OnTheirWay() == 1);
    CHECK(box.FreeBook() == 0u);
    CHECK(!box.Tear(id));  // once
    box.Post(other, 3.0);
    CHECK(!box.Tear(other));  // on the road: too late
    CHECK(box.Find(other) != nullptr);
}

TEST("correspondence: a letter torn up while its book is away retires the book (DKS-27)")
{
    Outbox box;
    const auto a = box.Seal(Mine(), 1.0, 1.0, 0);
    CHECK(box.Tear(a, true).has_value());  // its book was dropped somewhere
    CHECK(box.Retired(0));
    CHECK(box.FreeBook() == 1u);  // a new letter never lands in the book still lying out there
    for (std::uint32_t b = 1; b < kSealedBooks; ++b) box.Seal(Mine(), 1.0, 1.0, b);
    CHECK(box.FreeBook() == 0u);  // unless every other book is in use
    Outbox back;
    CHECK(back.Read(box.Write(), Outbox::kVersion));
    CHECK(back.Retired(0) && !back.Retired(1));
    back.Recovered(0);  // the old copy picked up again
    CHECK(!back.Retired(0));
    Outbox kept;
    const auto b = kept.Seal(Mine(), 1.0, 1.0, 2);
    CHECK(kept.Tear(b, false).has_value());  // torn with the book in hand: nothing to retire
    CHECK(!kept.Retired(2));
    kept.Clear();
    CHECK(!kept.Retired(0));
}

TEST("correspondence: outside, the home is the one whose door is nearest within 15 m (DKS-35)")
{
    using namespace keepsakes::mail;
    const std::vector<std::string> homes{ "Skyrim.esm|0x165A7", "HearthFires.esm|0x3092;HearthFires.esm|0x3093" };
    CHECK(HomeByDoor({ { "Skyrim.esm|0x165A7", 400.0f } }, homes) == std::optional<std::size_t>(0));            // Breezehome's door
    CHECK(HomeByDoor({ { "HearthFires.esm|0x3093", 900.0f } }, homes) == std::optional<std::size_t>(1));        // any of a home's cells
    CHECK(!HomeByDoor({ { "Skyrim.esm|0x165A7", 1100.0f } }, homes));                                          // too far from it
    CHECK(!HomeByDoor({ { "Skyrim.esm|0x1A2B3", 100.0f } }, homes));                                           // a door into someone else's
    CHECK(HomeByDoor({ { "Skyrim.esm|0x165A7", 800.0f }, { "HearthFires.esm|0x3092", 300.0f } }, homes) == std::optional<std::size_t>(1));
    CHECK(!HomeByDoor({}, homes) && !HomeByDoor({ { "Skyrim.esm|0x165A7", 10.0f } }, {}));
}
