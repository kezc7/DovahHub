#include "Harness.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "core/CarePackage.h"
#include "core/LetterText.h"
#include "core/Mail.h"
#include "core/Poster.h"
#include "core/Spots.h"
#include "core/Threads.h"
#include "core/Trophy.h"
#include "core/Wall.h"

// DKS-54 to DKS-65: placing hints, the footprint and the nudge; a teammate's finish, the Hall of Fame and inscriptions;
// letters by correspondent; the posters' hold line and weathering; inns found from their doors; care packages
using namespace keepsakes;

namespace
{
    std::vector<std::uint8_t> ReadFile(const std::filesystem::path& a_path)
    {
        std::ifstream in(a_path, std::ios::binary);
        return { std::istreambuf_iterator<char>(in), {} };
    }

    poster::Fonts English()
    {
        const std::filesystem::path dir = KEEPSAKES_FONT_DIR;  // DHUB-217: src/features/keepsakes/data/fonts
        const auto [heading, body] = poster::FontFiles("en");
        poster::Fonts fonts;
        fonts.heading.Load(ReadFile(dir / heading));
        fonts.body.Load(ReadFile(dir / body));
        return fonts;
    }

    // the share of a band of rows darker than the parchment
    std::size_t DarkPixels(const texture::Image& a_image, int a_from, int a_to)
    {
        std::size_t n = 0;
        for (int y = a_from; y < a_to; ++y)
            for (int x = 0; x < a_image.width; ++x)
                if (a_image.At(x, y)[0] < 90) ++n;
        return n;
    }

    double Mean(const texture::Image& a_image, int a_channel)
    {
        double sum = 0;
        for (std::size_t i = 0; i < a_image.Pixels(); ++i) sum += a_image.rgba[i * 4 + a_channel];
        return sum / static_cast<double>(a_image.Pixels());
    }
}

TEST("placing: every reason the aim gives has words the player can act on (DKS-54)")
{
    CHECK(wall::HintKey("too low") == "Too low. Aim higher.");
    CHECK(wall::HintKey("too high") == "Too high. Aim lower.");
    CHECK(wall::HintKey("a floor, not a wall") == "That's the floor. Look at a wall.");
    CHECK(wall::HintKey("a ceiling, not a wall") == "That's the ceiling. Look at a wall.");
    CHECK(wall::HintKey("nothing within reach") == "Look at a wall within reach.");
    CHECK(wall::HintKey("the wall bends there") == "The wall bends here.");
    CHECK(wall::HintKey("something stands out of the wall there") == "Something is in the way on the wall.");
    CHECK(wall::HintKey("the wall doesn't reach its edge") == "Not enough flat wall here.");
    CHECK(wall::HintKey("the wall falls away there") == "Not enough flat wall here.");
    CHECK(wall::HintKey("no camera or world yet").empty());  // not the player's to fix
    CHECK(wall::HintKey("").empty());
    CHECK(wall::HintKey("anything new") == "That isn't a wall that can take it. Look at a wall.");
    // every reason OnWall and Flush give is one of the named ones
    std::string why;
    wall::OnWall({ { 0, 0, 0 }, { 0, 0, 1 } }, 0, {}, &why);
    CHECK(wall::HintKey(why) == "That's the floor. Look at a wall.");
    wall::Rules strict;
    strict.clampHeight = false;
    wall::OnWall({ { 0, 0, 10 }, { 0, 1, 0 } }, 0, strict, &why);
    CHECK(wall::HintKey(why) == "Too low. Aim higher.");
}

TEST("placing: a reason is said once it holds, again only when it changes or a while later (DKS-54)")
{
    wall::HintClock clock;
    CHECK(wall::Hint(clock, "Too low. Aim higher.", 10.0).empty());            // just now
    CHECK(wall::Hint(clock, "Too low. Aim higher.", 10.3).empty());            // not yet held long enough
    CHECK(wall::Hint(clock, "Too low. Aim higher.", 10.6) == "Too low. Aim higher.");
    CHECK(wall::Hint(clock, "Too low. Aim higher.", 11.0).empty());            // said already
    CHECK(wall::Hint(clock, "Too low. Aim higher.", 14.7) == "Too low. Aim higher.");  // a while later, again
    CHECK(wall::Hint(clock, "The wall bends here.", 15.0).empty());            // a new one waits its moment too
    CHECK(wall::Hint(clock, "The wall bends here.", 15.6) == "The wall bends here.");
    CHECK(wall::Hint(clock, "", 16.0).empty());                                // a good spot
    CHECK(wall::Hint(clock, "The wall bends here.", 16.1).empty());
    CHECK(wall::Hint(clock, "The wall bends here.", 16.7) == "The wall bends here.");  // news again after a good spot
}

TEST("placing: the nudge moves the height in steps, never past the rules' limits (DKS-54)")
{
    wall::Rules rules;  // 60 to 220 above the feet
    CHECK(wall::Step(0, 1) == wall::kNudgeStep);
    CHECK(wall::Step(0, -2) == -2 * wall::kNudgeStep);
    float nudge = 0;
    for (int i = 0; i < 20; ++i) nudge = wall::Step(nudge, 1);
    CHECK(nudge == wall::kNudgeMost);
    CHECK(wall::Nudged(150, 10, 0, rules) == 160);
    CHECK(wall::Nudged(215, 10, 0, rules) == 220);   // the top limit
    CHECK(wall::Nudged(65, -10, 0, rules) == 60);    // the bottom limit
    CHECK(wall::Nudged(1150, 0, 1000, rules) == 1150);  // from the player's feet, wherever they stand
}

TEST("placing: a standing trophy's footprint is its pedestal, off the wall, on the floor (DKS-54)")
{
    const auto small = trophy::Footprint("troll");
    const auto large = trophy::Footprint("bear");
    CHECK(small && large);
    CHECK(small->y1 > 0 && large->y1 > 0);  // never into the wall
    CHECK(std::abs((small->x2 - small->x1) - (trophy::parts::kSmallPedestal.x2 - trophy::parts::kSmallPedestal.x1)) < 0.01f);
    CHECK(std::abs((large->x2 - large->x1) - (trophy::parts::kLargePedestal.x2 - trophy::parts::kLargePedestal.x1)) < 0.01f);
    CHECK(std::abs(small->z1) < 0.01f && std::abs(large->z1) < 0.01f);  // its foot on the floor
    CHECK(!trophy::Footprint("dragon") && !trophy::Footprint("dragonPriest") && !trophy::Footprint("giant"));  // on the wall
    // the same place the mount puts it
    const auto layout = trophy::LayoutFor("troll", 150);
    CHECK(std::abs(small->y1 - (layout.stand.out + trophy::parts::kSmallPedestal.y1)) < 0.01f);
}

TEST("trophies: the player's blow counts; a teammate's only after real damage of the player's (DKS-58)")
{
    trophy::Credit c;
    c.byPlayer = true;
    CHECK(trophy::Credited(c).empty());
    c = {};
    CHECK(trophy::Credited(c) == "someone else's kill");  // a stranger's
    c.byTeammate = true;
    c.health = 800;
    c.playerDamage = 150;  // DovahDamage: under a quarter
    CHECK(!trophy::Credited(c).empty());
    c.playerDamage = 200;  // a quarter
    CHECK(trophy::Credited(c).empty());
    c.playerHits = 0;      // DovahDamage's numbers decide when there are any
    CHECK(trophy::Credited(c).empty());
    c.playerDamage = -1;   // without DovahDamage: the player's own hits
    c.playerHits = 2;
    CHECK(!trophy::Credited(c).empty());
    c.playerHits = trophy::kAssistHits;
    CHECK(trophy::Credited(c).empty());
    // a raised foe is still no trophy, whoever finished it (DKS-47)
    trophy::Table t;
    trophy::Kill  raised{ "wolf", "Wolf", "Wolf", 5 };
    raised.raised = true;
    CHECK(t.Judge(raised).empty());
}

TEST("trophies: inscriptions are cleaned and kept short, never cutting a letter in half (DKS-59)")
{
    CHECK(trophy::CleanInscription("  Killed at level 9 with three arrows left  ") == "Killed at level 9 with three arrows left");
    CHECK(trophy::CleanInscription("one\t\ttwo\nthree") == "one two three");
    CHECK(trophy::CleanInscription("bell\x07") == "bell");
    CHECK(trophy::CleanInscription("").empty());
    CHECK(trophy::CleanInscription(std::string(200, 'a')).size() == trophy::kInscription);
    // 100 two-byte letters: 80 kept, 160 bytes
    std::string umlauts;
    for (int i = 0; i < 100; ++i) umlauts += "\xC3\xBC";
    CHECK(trophy::CleanInscription(umlauts).size() == 2 * trophy::kInscription);
    // three-byte CJK characters stay whole
    std::string cjk;
    for (int i = 0; i < 90; ++i) cjk += "\xE9\xBE\x99";
    const auto kept = trophy::CleanInscription(cjk);
    CHECK(kept.size() == 3 * trophy::kInscription);
    CHECK(trophy::CleanInscription("half \xE9\xBE") == "half");  // a broken last character is dropped
}

TEST("trophies: pinned first, hidden left out, the bettered ones marked, all kept with the save (DKS-59)")
{
    trophy::Table t;
    auto&         low = t.Add({ 0, "troll", "Troll", "Troll", 10 });
    const auto    lowId = low.id;
    t.Add({ 0, "troll", "Troll", "Troll", 30 });
    auto& bear = t.Add({ 0, "bear", "Bear", "Bear", 8 });
    bear.pinned = true;
    const auto bearId = bear.id;
    CHECK(t.Superseded(*t.Find(lowId)));
    CHECK(!t.Superseded(*t.Find(2)));
    auto* lowRecord = t.Find(lowId);
    lowRecord->plaque = 7;  // on a wall: never marked
    CHECK(!t.Superseded(*lowRecord));
    lowRecord->plaque = 0;
    auto order = t.HallOfFame(false);
    CHECK(order.size() == 3 && order[0]->id == bearId && order[1]->id == 2 && order[2]->id == lowId);
    t.Find(lowId)->hidden = true;
    CHECK(t.HallOfFame(false).size() == 2);
    CHECK(t.HallOfFame(true).size() == 3);
    t.Find(2)->finisher = "Lydia";
    t.Find(2)->inscription = "Three arrows left";
    trophy::Table back;
    CHECK(back.Read(t.Write(), trophy::Table::kVersion));
    CHECK(back.Find(2)->finisher == "Lydia" && back.Find(2)->inscription == "Three arrows left");
    CHECK(back.Find(bearId)->pinned && !back.Find(bearId)->hidden && back.Find(lowId)->hidden);
}

TEST("letters: every letter goes with the person it's with, one thread each, in the order of their names (DKS-55)")
{
    using mail::Box;
    const std::vector<mail::ThreadRow> rows{
        { "Skyrim.esm|0x13BAB", "Ysolda", Box::Inbox, true },
        { "Skyrim.esm|0x13BAB", "Ysolda", Box::Inbox, false },
        { "Skyrim.esm|0x13BAB", "Ysolda", Box::Sent, false },
        { "Skyrim.esm|0x13BAB", "Ysolda", Box::Waiting, false },
        { "", "The steward of Whiterun", Box::Inbox, true },
        { "Skyrim.esm|0xA2C94", "Lydia", Box::Inbox, false },
    };
    const auto threads = mail::Threads(rows);
    CHECK(threads.size() == 3);
    CHECK(threads[0].name == "Lydia" && threads[1].name == "The steward of Whiterun" && threads[2].name == "Ysolda");
    CHECK(threads[2].id == "Skyrim.esm|0x13BAB" && threads[2].letters == 4 && threads[2].unread == 1 && threads[2].waiting == 1 && threads[2].sent == 1);
    CHECK(threads[1].id == "name:The steward of Whiterun");
    CHECK(mail::BoxName(Box::Inbox) == "inbox" && mail::BoxName(Box::Waiting) == "waiting" && mail::BoxName(Box::Sent) == "sent");
}

TEST("posters: the hold's line and weathering change the poster only when set (DKS-56)")
{
    CHECK(poster::Weathering(0) == 0 && poster::Weathering(2.9) == 0 && poster::Weathering(-5) == 0);
    CHECK(poster::Weathering(3) == 1 && poster::Weathering(9.9) == 1);
    CHECK(poster::Weathering(10) == 2 && poster::Weathering(30) == poster::kMostWeathered && poster::Weathering(500) == poster::kMostWeathered);
    poster::Spec spec{ bounty::Tier::Wanted, 1200, "en", "A Nord man", "", 5 };
    const auto   plain = poster::Describe(spec, "face");
    CHECK(plain.find("hold") == std::string::npos && plain.find("weathered") == std::string::npos);  // as before: the same texture name
    const auto fonts = English();
    const auto face = poster::Silhouette(5);
    const auto before = poster::Draw(spec, fonts, face);
    spec.hold = "Whiterun";
    CHECK(poster::Describe(spec, "face") != plain);
    const auto lined = poster::Draw(spec, fonts, face);
    CHECK(DarkPixels(lined, poster::kHeight - 40, poster::kHeight - 12) > DarkPixels(before, poster::kHeight - 40, poster::kHeight - 12) + 100);
    spec.weathering = poster::kMostWeathered;
    const auto worn = poster::Draw(spec, fonts, face);
    CHECK(poster::Describe(spec, "face").find("weathered:3") != std::string::npos);
    CHECK(Mean(worn, 2) < Mean(lined, 2) - 10);   // blue goes first: it yellows
    CHECK(Mean(worn, 0) < Mean(lined, 0));         // and darkens
    CHECK(poster::Draw(spec, fonts, face).rgba == worn.rgba);  // the same every time
}

TEST("posters: an inn found from its door is kept as a door spot, once a hold (DKS-61)")
{
    spots::Spot found;
    found.hold = "Falkreath";
    found.kind = "inn";
    found.world = "Skyrim.esm|0x3C";
    found.door = "SomeCity.esp|0x801";
    found.x = 100.04f, found.y = -200.0f, found.z = 30.0f, found.heading = 90.0f;
    found.approx = true;
    const auto text = spots::AppendFound("", found);
    std::string why;
    const auto  back = spots::Parse(text, &why);
    CHECK(why.empty() && back.size() == 1);
    CHECK(back[0].hold == "Falkreath" && back[0].kind == "inn" && back[0].door == "SomeCity.esp|0x801" && back[0].approx);
    CHECK(spots::HasInnSpot(back, "Falkreath") && !spots::HasInnSpot(back, "Whiterun"));
    const auto two = spots::Parse(spots::AppendFound(text, found));
    CHECK(two.size() == 2);
    spots::Spot gate = found;
    gate.kind = "gate";
    CHECK(!spots::HasInnSpot({ gate }, "Falkreath"));  // a gate isn't an inn
}

TEST("care packages: a friend's trade, small gifts, the same letter always deciding the same way (DKS-65)")
{
    using mail::Trade;
    using mail::Trigger;
    CHECK(mail::TradeOf({ mail::kJobBlacksmith }, false) == Trade::Smith);
    CHECK(mail::TradeOf({ mail::kJobInnServer }, false) == Trade::Innkeeper);
    CHECK(mail::TradeOf({ mail::kJobFarmer, mail::kJobBlacksmith }, false) == Trade::Smith);
    CHECK(mail::TradeOf({ mail::kJobBlacksmith }, true) == Trade::Family);  // the spouse's first
    CHECK(mail::TradeOf({}, false) == Trade::None);
    for (const auto trade : { Trade::Smith, Trade::Miner, Trade::Apothecary, Trade::Innkeeper, Trade::Farmer, Trade::Hostler, Trade::Priest, Trade::Family }) {
        const auto gift = mail::GiftOf(trade);
        CHECK(gift && gift->form && gift->count >= 1 && gift->count <= 3 && !gift->line.empty());
    }
    CHECK(!mail::GiftOf(Trade::None));
    // only answers to keeping in touch, thanks and gifts; only friends (or the spouse)
    std::size_t smith = 0, family = 0;
    for (int i = 0; i < 1000; ++i) {
        const auto key = "reply:" + std::to_string(i);
        CHECK(!mail::CarePackage(Trigger::ReplyApology, Trade::Smith, 3, key));
        CHECK(!mail::CarePackage(Trigger::ReplyInvite, Trade::Smith, 3, key));
        CHECK(!mail::CarePackage(Trigger::ReplyKeepInTouch, Trade::Smith, 0, key));
        CHECK(!mail::CarePackage(Trigger::ReplyKeepInTouch, Trade::None, 3, key));
        if (mail::CarePackage(Trigger::ReplyKeepInTouch, Trade::Smith, 1, key)) ++smith;
        if (mail::CarePackage(Trigger::ReplyThank, Trade::Family, 0, key)) ++family;
        CHECK(mail::CarePackage(Trigger::ReplyGift, Trade::Farmer, 2, key).has_value() == mail::CarePackage(Trigger::ReplyGift, Trade::Farmer, 2, key).has_value());
    }
    CHECK(smith > 150 && smith < 250);   // about one in five
    CHECK(family > 250 && family < 350); // about three in ten
}

TEST("care packages: the letter says what came with it, and keeps it with the save (DKS-65)")
{
    mail::Letter l;
    l.trigger = mail::Trigger::ReplyKeepInTouch;
    l.voice = mail::Voice::Warm;
    l.from = "Skyrim.esm|0x13BB9";
    l.fromName = "Adrianne Avenicci";
    l.key = "reply:7";
    const auto without = mail::Compose(l, "en", "Dovahkiin").body;
    l.care = static_cast<std::uint8_t>(mail::Trade::Smith);
    const auto with = mail::Compose(l, "en", "Dovahkiin").body;
    CHECK(with.size() > without.size() && with.find("iron ingots") != std::string::npos);
    mail::Mail m;
    m.Queue(l, 1.0);
    mail::Mail back;
    CHECK(back.Read(m.Write(), mail::Mail::kVersion));
    CHECK(back.All().size() == 1 && back.All()[0].care == static_cast<std::uint8_t>(mail::Trade::Smith));
}

TEST("kept posters: where one hangs is kept with the save, and its book isn't given again while it hangs (DKS-57)")
{
    spots::Keepsakes k;
    k.Put({ 3, "Whiterun", bounty::Tier::Wanted, 1200, 1.0, 2.0, "kept-3.png" });
    k.Put({ 5, "Rift", bounty::Tier::DeadOrAlive, 3100, 4.0, 5.0, "kept-5.png" });
    CHECK(k.Hung().empty());
    auto* hung = k.ForBook(5);
    CHECK(hung != nullptr);
    hung->placed = 42;
    hung->home = "Breezehome";
    CHECK(k.Hung() == std::vector<std::uint32_t>{ 5 });
    spots::Keepsakes back;
    CHECK(back.Read(k.Write(), spots::Keepsakes::kVersion));
    CHECK(back.ForBook(5)->placed == 42 && back.ForBook(5)->home == "Breezehome" && back.ForBook(3)->placed == 0);
    // every book has a keepsake and book 5's is the oldest, but it hangs: the next keepsake takes the oldest of the rest
    spots::Keepsakes full;
    for (std::uint32_t b = 0; b < 6; ++b) full.Put({ b, "Whiterun", bounty::Tier::Wanted, 1000, 1.0, b == 5 ? 0.5 : 10.0 + b, "" });
    full.ForBook(5)->placed = 7;
    CHECK(full.FreeBook(6, {}) == 5u);           // not counting what hangs, the oldest is book 5
    CHECK(full.FreeBook(6, full.Hung()) == 0u);  // counting it, book 0 (the next oldest)
}
