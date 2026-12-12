// DHUB-223 (DHUB-221's groundwork): the upgraded Companion HUD's rules that don't need the game (src/CompanionHudModel.h):
// each member's state, the order, the size steps, the "+N more" fold and its danger rule, the rounding and the diff, the
// placement maths, when the HUD shows, damage per second, and its [CompanionHUD] section of DovahHub.ini.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

// DovahHub's own build includes <Windows.h>, whose min and max are macros: the model has to compile under them, as it
// does in main.cpp, so this test has them too.
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#include "CompanionHudModel.h"
#undef min
#undef max

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)

using namespace DovahHub::CompanionHudModel;

namespace
{
    Sample Near(std::uint32_t a_id, const char* a_name, float a_health = 100.0f)
    {
        Sample s;
        s.id = a_id;
        s.name = a_name;
        s.level = 20;
        s.health = a_health;
        s.healthMax = 100.0f;
        s.magicka = 50.0f;
        s.magickaMax = 100.0f;
        s.stamina = 100.0f;
        s.staminaMax = 100.0f;
        s.loaded = true;
        s.distance = 300.0f;
        return s;
    }

    bool Near(float a, float b) { return std::fabs(a - b) < 0.5f; }
}

int main()
{
    // ---- percent: whole numbers, clamped, 0 for nonsense
    CHECK(Percent(50.0f, 100.0f) == 50);
    CHECK(Percent(33.4f, 100.0f) == 33);
    CHECK(Percent(150.0f, 100.0f) == 100);
    CHECK(Percent(-5.0f, 100.0f) == 0);
    CHECK(Percent(10.0f, 0.0f) == 0);
    CHECK(Percent(std::nanf(""), 100.0f) == 0);
    CHECK(Percent(10.0f, INFINITY) == 0);

    // ---- state: fallen over everything, then away, then down
    {
        auto s = Near(1, "Lydia");
        CHECK(StateOf(s) == State::Active);
        s.bleedout = true;
        CHECK(StateOf(s) == State::Down);
        s.distance = kAwayUnits + 1.0f;
        CHECK(StateOf(s) == State::Away);
        s.distance = 100.0f;
        s.loaded = false;
        CHECK(StateOf(s) == State::Away);
        s.dead = true;
        CHECK(StateOf(s) == State::Fallen);
        auto nan = Near(2, "Serana");
        nan.distance = std::nanf("");
        CHECK(StateOf(nan) == State::Away);  // a distance that isn't a number is never "near"
    }

    // ---- DFC's activity words
    CHECK(ActivityFromDfc("waiting") == Activity::Waiting);
    CHECK(ActivityFromDfc("relaxing") == Activity::Relaxing);
    CHECK(ActivityFromDfc("home") == Activity::Home);
    CHECK(ActivityFromDfc("following") == Activity::None);
    CHECK(ActivityFromDfc("") == Activity::None);

    // ---- direction: past 15 m or behind the camera; 15-degree steps; metres
    {
        auto s = Near(1, "Mjoll");
        s.bearing = 10.0f;
        CHECK(!ShowsDirection(s));
        s.distance = 16.0f * kUnitsPerMetre;
        CHECK(ShowsDirection(s));
        s.distance = 200.0f;
        s.bearing = 135.0f;
        CHECK(ShowsDirection(s));
        s.bearing = -100.0f;
        CHECK(ShowsDirection(s));
        s.loaded = false;
        CHECK(!ShowsDirection(s));  // away: no live arrow
    }
    CHECK(ArrowDegrees(0.0f) == 0);
    CHECK(ArrowDegrees(7.0f) == 0);
    CHECK(ArrowDegrees(8.0f) == 15);
    CHECK(ArrowDegrees(-15.0f) == 345);
    CHECK(ArrowDegrees(180.0f) == 180);
    CHECK(ArrowDegrees(-180.0f) == 180);
    CHECK(ArrowDegrees(540.0f) == 180);
    CHECK(ArrowDegrees(std::nanf("")) == 0);
    CHECK(Metres(31.0f * kUnitsPerMetre) == 31);
    CHECK(Metres(-1.0f) == 0);

    // ---- order: DFC's slots first, then join order, then form ID; rows never move with vitals
    {
        JoinOrder joined;
        joined.See({ 0x30, 0x10 });
        joined.See({ 0x20, 0x10 });
        CHECK(Order({ 0x10, 0x20, 0x30 }, {}, joined) == (std::vector<std::uint32_t>{ 0x30, 0x10, 0x20 }));
        CHECK(Order({ 0x10, 0x20, 0x30 }, { 0x20 }, joined) == (std::vector<std::uint32_t>{ 0x20, 0x30, 0x10 }));
        CHECK(Order({ 0x99, 0x10, 0x05 }, {}, joined) == (std::vector<std::uint32_t>{ 0x10, 0x05, 0x99 }));
        joined.Clear();
        CHECK(Order({ 0x30, 0x10 }, {}, joined) == (std::vector<std::uint32_t>{ 0x10, 0x30 }));
    }

    // ---- size: Auto is Full up to 4, Compact up to 8, Minimal past that; a fixed size stays
    CHECK(ChooseSize(Size::Auto, 1) == Size::Full);
    CHECK(ChooseSize(Size::Auto, 4) == Size::Full);
    CHECK(ChooseSize(Size::Auto, 5) == Size::Compact);
    CHECK(ChooseSize(Size::Auto, 8) == Size::Compact);
    CHECK(ChooseSize(Size::Auto, 9) == Size::Minimal);
    CHECK(ChooseSize(Size::Full, 20) == Size::Full);
    CHECK(Smaller(Size::Full) == Size::Compact);
    CHECK(Smaller(Size::Compact) == Size::Minimal);
    CHECK(Smaller(Size::Minimal) == Size::Minimal);

    // ---- the fold: room for everyone folds nothing
    {
        const auto f = Fold({ { 1, false }, { 2, false } }, 8);
        CHECK(f.shown == (std::vector<std::uint32_t>{ 1, 2 }));
        CHECK(f.hidden.empty());
    }
    // ten, eight rows: the last two fold
    {
        std::vector<FoldRow> rows;
        for (std::uint32_t i = 1; i <= 10; ++i) rows.push_back({ i, false });
        const auto f = Fold(rows, 8);
        CHECK(f.shown.size() == 8 && f.shown.back() == 8);
        CHECK(f.hidden == (std::vector<std::uint32_t>{ 9, 10 }));
        // the danger rule: the 10th, in danger, takes the 8th's row; rows above it never move
        rows[9].danger = true;
        const auto g = Fold(rows, 8);
        CHECK(g.shown == (std::vector<std::uint32_t>{ 1, 2, 3, 4, 5, 6, 7, 10 }));
        CHECK(g.hidden == (std::vector<std::uint32_t>{ 8, 9 }));
        // two in danger: the 7th and 8th give way, in order
        rows[8].danger = true;
        const auto h = Fold(rows, 8);
        CHECK(h.shown == (std::vector<std::uint32_t>{ 1, 2, 3, 4, 5, 6, 9, 10 }));
        // a visible member already in danger keeps their row; the healthy ones below give way
        std::vector<FoldRow> mixed;
        for (std::uint32_t i = 1; i <= 10; ++i) mixed.push_back({ i, i == 8 || i == 10 });
        const auto m = Fold(mixed, 8);
        CHECK(m.shown == (std::vector<std::uint32_t>{ 1, 2, 3, 4, 5, 6, 8, 10 }));
        CHECK(m.hidden == (std::vector<std::uint32_t>{ 7, 9 }));
        CHECK(h.hidden == (std::vector<std::uint32_t>{ 7, 8 }));
        // everyone visible already in danger: nobody gives way, the hidden stay hidden (and their pips show it)
        for (auto& row : rows) row.danger = true;
        const auto k = Fold(rows, 8);
        CHECK(k.shown.size() == 8 && k.shown.back() == 8);
        CHECK(k.hidden == (std::vector<std::uint32_t>{ 9, 10 }));
        // a cap below 1 is 1
        CHECK(Fold(rows, 0).shown.size() == 1);
    }
    CHECK(PipBand(100) == 2 && PipBand(61) == 2 && PipBand(60) == 1 && PipBand(31) == 1 && PipBand(30) == 0 && PipBand(0) == 0);

    // ---- rows: what the page gets
    {
        auto s = Near(1, "Lydia", 18.0f);
        s.inCombat = true;
        auto row = MakeRow(s, 25);
        CHECK(row.health == 18 && row.magicka == 50 && row.stamina == 100);
        CHECK(row.low && row.inCombat && InDanger(row));
        CHECK(PreventsIdle(MakeRow(Near(2, "Folded", 50.0f), 25)));
        CHECK(PreventsIdle(MakeRow(Near(2, "Folded", 90.0f), 25)));
        CHECK(!PreventsIdle(MakeRow(Near(2, "Folded", 91.0f), 25)));
        CHECK(row.arrow == -1);
        // down: health reads empty, no pulse, still in danger
        s.bleedout = true;
        row = MakeRow(s, 25);
        CHECK(row.state == State::Down && row.health == 0 && !row.low && InDanger(row) && PreventsIdle(row));
        // fallen: empty, not fighting, not in danger
        s.bleedout = false;
        s.dead = true;
        row = MakeRow(s, 25);
        CHECK(row.state == State::Fallen && row.health == 0 && !row.inCombat && !InDanger(row));
        // away: vitals that aren't live are never shown as if they were
        auto away = Near(2, "Serana", 40.0f);
        away.loaded = false;
        row = MakeRow(away, 25);
        CHECK(row.state == State::Away && row.health == 0 && row.magicka == 0 && !row.low && row.arrow == -1);
        // an arrow and metres past 15 m
        auto far = Near(3, "Farkas");
        far.distance = 48.0f * kUnitsPerMetre;
        far.bearing = 44.0f;
        row = MakeRow(far, 25);
        CHECK(row.arrow == 45 && row.metres == 48);
        // a summon's seconds, rounded up
        Sample atronach = Near(4, "Flame Atronach");
        atronach.kind = Kind::Summon;
        atronach.owner = 1;
        atronach.secondsLeft = 37.2f;
        CHECK(MakeRow(atronach, 25).secondsLeft == 38);
        atronach.secondsLeft = -1.0f;
        CHECK(MakeRow(atronach, 25).secondsLeft == -1);
    }

    // ---- the diff: a still party sends nothing
    {
        const std::vector<Row> a{ MakeRow(Near(1, "Lydia"), 25), MakeRow(Near(2, "Serana"), 25) };
        CHECK(Compare(a, a).Empty());
        // a change too small to round to a new percent sends nothing
        auto moved = Near(1, "Lydia");
        moved.health = 99.8f;
        CHECK(Compare(a, { MakeRow(moved, 25), a[1] }).Empty());
        // one bar moving sends that row only
        moved.health = 90.0f;
        const auto d = Compare(a, { MakeRow(moved, 25), a[1] });
        CHECK(d.changed.size() == 1 && d.changed[0].id == 1 && d.removed.empty() && !d.reordered);
        // someone leaving: removed, and the others haven't moved
        const auto e = Compare(a, { a[1] });
        CHECK(e.changed.empty() && e.removed == (std::vector<std::uint32_t>{ 1 }) && !e.reordered);
        // someone joining at the end: changed, nothing moved
        const auto f = Compare(a, { a[0], a[1], MakeRow(Near(3, "Mjoll"), 25) });
        CHECK(f.changed.size() == 1 && f.changed[0].id == 3 && !f.reordered);
        // a swap (the danger rule): reordered, with no row changed
        const auto g = Compare(a, { a[1], a[0] });
        CHECK(g.changed.empty() && g.reordered);
        // a portrait saved again under the same name, and the fight's damage line: the row is sent again
        auto refaced = a[0];
        refaced.face = "portraits/lydia.png";
        CHECK(Compare(a, { refaced, a[1] }).changed.size() == 1);
        auto again = refaced;
        again.faceVersion = 2;
        CHECK(Compare({ refaced, a[1] }, { again, a[1] }).changed.size() == 1);
        auto fighting = a[1];
        fighting.dealt = 312;
        fighting.kills = 2;
        CHECK(Compare(a, { a[0], fighting }).changed.size() == 1);
        CHECK(KindKey(Kind::Player) == "player" && KindKey(Kind::Mount) == "mount" && KindKey(Kind::Member) == "member");
    }

    // ---- bearing: from where the camera looks, clockwise
    {
        // looking north (+Y) from the origin
        CHECK(Near(Bearing(0, 1, 0, 0, 0, 500), 0.0f));       // ahead
        CHECK(Near(Bearing(0, 1, 0, 0, 500, 0), 90.0f));      // east: to the right
        CHECK(Near(Bearing(0, 1, 0, 0, -500, 0), -90.0f));    // west: to the left
        CHECK(Near(std::fabs(Bearing(0, 1, 0, 0, 0, -500)), 180.0f));  // behind
        // looking east: north is to the left
        CHECK(Near(Bearing(1, 0, 0, 0, 0, 500), -90.0f));
        // the camera not at the origin, looking north-east; the member due east of it
        CHECK(Near(Bearing(0.7071f, 0.7071f, 1000, 2000, 1500, 2000), 45.0f));
        // a forward vector of any length; nothing to go by gives 0
        CHECK(Near(Bearing(0, 30, 0, 0, 400, 400), 45.0f));
        CHECK(Near(Bearing(0, 0, 0, 0, 400, 400), 0.0f));
        CHECK(Near(Bearing(0, 1, 10, 10, 10, 10), 0.0f));
        // it feeds the arrow and the "behind you" rule
        CHECK(ArrowDegrees(Bearing(0, 1, 0, 0, 500, 0)) == 90);
        CHECK(ArrowDegrees(Bearing(0, 1, 0, 0, -500, 0)) == 270);
    }

    // ---- faces: who wants one, and how big the slot is
    {
        const std::vector<std::uint32_t> shown{ 7, 3, 9 };
        CHECK(FacesWanted(shown, Size::Full, true, true) == shown);
        CHECK(FacesWanted(shown, Size::Compact, true, true).empty());
        CHECK(FacesWanted(shown, Size::Minimal, true, true).empty());
        CHECK(FacesWanted(shown, Size::Full, false, true).empty());   // Portraits off
        CHECK(FacesWanted(shown, Size::Full, true, false).empty());   // hidden: a menu, a load, switched off
        // Auto: four members are Full and want faces; a fifth makes every row Compact and none do
        CHECK(FacesWanted(shown, ChooseSize(Size::Auto, 4), true, true).size() == 3);
        CHECK(FacesWanted(shown, ChooseSize(Size::Auto, 5), true, true).empty());
        // the slot: 2.75 of the kit's rem, which follows the screen
        CHECK(Near(RemPixels(1920, 1080), 16.32f));
        CHECK(FacePixels(100, 1920, 1080) == 45);
        CHECK(FacePixels(160, 1920, 1080) == 72);
        CHECK(FacePixels(100, 2560, 1440) == 60);
        CHECK(FacePixels(100, 3440, 1440) == 66);  // 21:9: the height decides
        CHECK(FacePixels(60, 1280, 720) == 18);
        CHECK(Near(RemPixels(800, 600), 10.0f) && FacePixels(80, 800, 600) == 22);  // never below the kit's 10 px rem
    }

    // ---- placement: the anchor and offset, on screen at any resolution or aspect
    {
        // the default is today's strip's place, 2.5% in and 12% down, so nobody's HUD moves after the update
        const Placement start;
        auto d = Place(start, 172, 52, 1920, 1080);
        CHECK(Near(d.left, 48.0f) && Near(d.top, 129.6f));
        CHECK(Presets().front().second == start);
        const Placement topLeft{ Anchor::TopLeft, 0.026f, 0.12f, 100 };
        auto r = Place(topLeft, 320, 240, 1920, 1080);
        CHECK(Near(r.left, 49.9f) && Near(r.top, 129.6f));
        // 21:9: the same corner, the same share of the screen
        r = Place(topLeft, 320, 240, 3440, 1440);
        CHECK(Near(r.left, 89.4f) && Near(r.top, 172.8f));
        // a right anchor counts inwards from the right
        const Placement topRight{ Anchor::TopRight, 0.026f, 0.12f, 100 };
        r = Place(topRight, 320, 240, 1920, 1080);
        CHECK(Near(r.left + r.width, 1920 - 49.9f));
        // bottom centre: centred, up from the bottom
        const Placement bottom{ Anchor::Bottom, 0.0f, 0.105f, 100 };
        r = Place(bottom, 800, 200, 1920, 1080);
        CHECK(Near(r.left, 560.0f) && Near(r.top + r.height, 1080 - 113.4f));
        // an offset that would push it off screen is held on screen; a HUD bigger than the screen fits it
        r = Place({ Anchor::TopLeft, 0.98f, 0.98f, 100 }, 320, 240, 1920, 1080);
        CHECK(r.left + r.width <= 1920.0f && r.top + r.height <= 1080.0f && r.left >= 0 && r.top >= 0);
        r = Place(topLeft, 4000, 3000, 1920, 1080);
        CHECK(r.left == 0 && r.top == 0 && r.width == 1920 && r.height == 1080);
        // 16:10
        r = Place(topRight, 320, 240, 1920, 1200);
        CHECK(Near(r.top, 144.0f));

        // FromRect is Place's inverse: where the player leaves it is where it comes back, at any resolution
        for (const auto& preset : Presets()) {
            const auto placed = Place(preset.second, 330, 260, 1920, 1080);
            const auto saved = FromRect(placed, 1920, 1080, 110);
            CHECK(saved.scale == 110);
            const auto again = Place(saved, 330, 260, 1920, 1080);
            CHECK(Near(again.left, placed.left) && Near(again.top, placed.top));
        }
        // the anchor follows the HUD's centre, by thirds
        CHECK(FromRect({ 1500, 80, 300, 200 }, 1920, 1080, 100).anchor == Anchor::TopRight);
        CHECK(FromRect({ 810, 860, 300, 150 }, 1920, 1080, 100).anchor == Anchor::Bottom);
        CHECK(FromRect({ 40, 400, 300, 200 }, 1920, 1080, 100).anchor == Anchor::Left);
        // left of the centre line, in the middle third: a centre anchor with an offset that goes left, and back
        const auto leftOfCentre = FromRect({ 700, 40, 300, 200 }, 1920, 1080, 100);
        CHECK(leftOfCentre.anchor == Anchor::Top && leftOfCentre.x < 0.0f);
        CHECK(Near(Place(leftOfCentre, 300, 200, 1920, 1080).left, 700.0f));
        // scale is held to 60..160
        CHECK(FromRect({ 0, 0, 10, 10 }, 1920, 1080, 500).scale == kScaleMax);
        CHECK(FromRect({ 0, 0, 10, 10 }, 1920, 1080, 5).scale == kScaleMin);
        CHECK(Presets().size() == 8);
    }

    // ---- when it shows
    {
        Visibility v;
        CHECK(v.Update(Show::Always, false, false, 0.0));
        CHECK(!v.Update(Show::InCombat, false, false, 0.0));
        // a fight shows it a second in, not before
        CHECK(!v.Update(Show::InCombat, true, false, 10.0));
        CHECK(!v.Update(Show::InCombat, true, false, 10.5));
        CHECK(v.Update(Show::InCombat, true, false, 11.0));
        // a moment's break in the fight keeps it
        CHECK(v.Update(Show::InCombat, false, false, 12.0));
        CHECK(v.Update(Show::InCombat, true, false, 12.25));
        // the fight ends: it stays 5 seconds, then goes
        CHECK(v.Update(Show::InCombat, false, false, 20.0));
        CHECK(v.Update(Show::InCombat, false, false, 24.9));
        CHECK(!v.Update(Show::InCombat, false, false, 25.0));
        // a fight shorter than the delay never shows it
        CHECK(!v.Update(Show::InCombat, true, false, 30.0));
        CHECK(!v.Update(Show::InCombat, false, false, 30.5));
        CHECK(!v.Update(Show::InCombat, false, false, 31.0));
        // hurt
        CHECK(v.Update(Show::WhenHurt, false, true, 40.0));
        CHECK(!v.Update(Show::WhenHurt, false, false, 40.1));
        CHECK(v.Update(Show::InCombatOrHurt, false, true, 41.0));
        // a reset forgets the fight
        v.Update(Show::InCombat, true, false, 50.0);
        CHECK(v.Update(Show::InCombat, true, false, 52.0));
        v.Reset();
        CHECK(!v.Update(Show::InCombat, false, false, 52.1));
    }

    // ---- damage per second over the last 10 seconds
    {
        DamageWindow w;
        CHECK(w.PerSecond() == 0);
        w.Add(0.0, 100.0);
        CHECK(w.PerSecond() == 0);
        w.Add(5.0, 300.0);
        CHECK(w.PerSecond() == 20);
        w.Add(10.0, 410.0);
        CHECK(w.PerSecond() == 31);
        // older than 10 seconds drops out
        w.Add(15.0, 410.0);
        CHECK(w.PerSecond() == 11);
        // a total that went down (a load) starts over
        w.Add(16.0, 0.0);
        CHECK(w.PerSecond() == 0);
        w.Add(17.0, std::nan(""));
        CHECK(w.PerSecond() == 0);
    }

    // ---- the settings file: defaults, round trip, bad values keep their defaults and are named
    {
        const Settings defaults;
        CHECK(ReadSettings("") == defaults);
        CHECK(defaults.show == Show::Always && defaults.size == Size::Auto && defaults.mostRows == 8 && defaults.lowPercent == 25 && defaults.opacity == 90);
        CHECK(!defaults.showSelf && !defaults.fadeIdle && defaults.summons && defaults.mounts && defaults.away && !defaults.horizontal);

        Settings s;
        s.place = { Anchor::BottomRight, 0.031f, 0.2f, 115 };
        s.horizontal = true;
        s.opacity = 55;
        s.show = Show::InCombatOrHurt;
        s.fadeIdle = true;
        s.showSelf = true;
        s.summons = false;
        s.mounts = false;
        s.away = false;
        s.size = Size::Compact;
        s.mostRows = 11;
        s.portraits = false;
        s.level = false;
        s.combatState = false;
        s.lowWarning = false;
        s.lowPercent = 40;
        s.direction = false;
        s.damageLine = false;
        s.key = 0x23;
        s.place = { Anchor::Top, -0.12f, 0.085f, 90 };  // left of the centre line: a centre anchor's offset goes either way
        std::vector<std::string> bad;
        const auto back = ReadSettings(WriteSettings(s), &bad);
        CHECK(bad.empty());
        CHECK(back == s);
        // CRLF, as Notepad saves it
        std::string crlf;
        for (const char c : WriteSettings(s)) {
            if (c == '\n') crlf += '\r';
            crlf += c;
        }
        CHECK(ReadSettings(crlf) == s);

        bad.clear();
        const auto broken = ReadSettings("[CompanionHUD]\nScale=400\nOpacity=abc\nShow=sometimes\nMostRows=2\nAnchor=middle\nOffsetX=1.5\nSummons=yes\nLowHealthPercent=5\nKey=300\n", &bad);
        CHECK(broken == defaults);
        CHECK(bad.size() == 9);
        // keys it doesn't know are left alone
        bad.clear();
        CHECK(ReadSettings("[CompanionHUD]\nFrobnicate=1\n; a comment\n# another\n", &bad) == defaults && bad.empty());
        Settings one;
        CHECK(!ReadSetting(one, "Frobnicate", "1") && one == defaults);
        CHECK(ReadSetting(one, "Scale", "120") && one.place.scale == 120);

        // Only [CompanionHUD] counts: the same names elsewhere in DovahHub.ini, or before any section, change nothing,
        // and the section can sit anywhere in the file, between others.
        const std::string ini =
            "Scale=150\n"
            "[People]\nCompanionHUD=true\nAutoPortraits=true\nShow=combat\n"
            "[ CompanionHUD ]\r\nScale=80\r\nShow=hurt\r\n"
            "[Web]\nOpacity=40\nWebPort=8770\n";
        bad.clear();
        const auto mixed = ReadSettings(ini, &bad);
        CHECK(bad.empty());
        CHECK(mixed.place.scale == 80 && mixed.show == Show::WhenHurt && mixed.opacity == defaults.opacity);
        CHECK(ReadSettings("[People]\nScale=150\n") == defaults);
        // DovahHub.ini with the section written into it reads back to the same settings
        CHECK(ReadSettings("[People]\nCompanionHUD=true\n" + WriteSettings(s) + "[Web]\nWebPort=8770\n") == s);
        CHECK(WriteSettings(s).starts_with("[CompanionHUD]\n"));
    }

    std::cout << "companion-hud-model: all checks passed" << std::endl;
    return 0;
}
