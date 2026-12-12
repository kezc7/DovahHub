#pragma once
// DHUB-221 / DHUB-223: the upgraded Companion HUD's rules that don't need the game, so tests can hold them
// (tests/companion-hud-model.cpp). Players know it as the party card. The Companion HUD is DHUB-201's strip (hub/CompanionHud.inc, web/companion-hud.html);
// the player calls it the party card. The game's side reads actors on the game thread and fills Sample; everything from
// there to what the page is sent lives here: each member's state, the order, the size, the "+N more" fold with the
// danger rule, the rounding and the diff, the placement maths, when the HUD shows, damage per second, and its section
// of DovahHub.ini. No game types and no CommonLib.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace DovahHub::CompanionHudModel
{
    // ------------------------------------------------------------------ numbers --
    inline constexpr float kUnitsPerMetre = 70.0f;        // the game's units: about 1.43 cm each
    // Further than this (two cells, about 117 m) a member is away: a loaded member nearer has live vitals and an arrow.
    inline constexpr float kAwayUnits = 8192.0f;
    inline constexpr float kDirectionUnits = 15.0f * kUnitsPerMetre;  // the arrow shows past 15 m, or behind the camera
    inline constexpr int kArrowStep = 15;                 // the arrow turns in 15-degree steps

    // -------------------------------------------------------------- one member --
    enum class Kind : std::uint8_t
    {
        Member,  // a follower in the party
        Summon,  // a commanded actor: shown under its owner
        Mount,   // a horse: shown on its rider's row
        Player,  // the player's own row, first, with Show yourself on
    };

    inline std::string_view KindKey(Kind a_kind)
    {
        switch (a_kind) {
        case Kind::Summon: return "summon";
        case Kind::Mount: return "mount";
        case Kind::Player: return "player";
        default: return "member";
        }
    }

    enum class State : std::uint8_t
    {
        Active,  // loaded, near, alive
        Down,    // bleeding out (an essential member)
        Fallen,  // dead, body still near
        Away,    // not loaded, or loaded but further than kAwayUnits
    };

    // DFC's activity for one of its members (GetPartyJson "activity"); None without DFC or for anyone else.
    enum class Activity : std::uint8_t
    {
        None,
        Waiting,
        Relaxing,
        Home,
    };

    inline Activity ActivityFromDfc(std::string_view a_activity)
    {
        if (a_activity == "waiting" || a_activity == "wait") return Activity::Waiting;
        if (a_activity == "relaxing" || a_activity == "relax") return Activity::Relaxing;
        if (a_activity == "home") return Activity::Home;
        return Activity::None;
    }

    inline std::string_view ActivityKey(Activity a_activity)
    {
        switch (a_activity) {
        case Activity::Waiting: return "waiting";
        case Activity::Relaxing: return "relaxing";
        case Activity::Home: return "home";
        default: return "";
        }
    }

    // What the game's side reads for one actor, once a poll. Values are the game's own: current and maximum actor
    // values, units, degrees.
    struct Sample
    {
        std::uint32_t id = 0;     // the reference's form ID
        std::uint32_t owner = 0;  // Summon: who commands it; Mount: who rides it; 0 for a member
        Kind kind = Kind::Member;
        std::string name;
        int level = 0;
        float health = 0.0f, healthMax = 0.0f;
        float magicka = 0.0f, magickaMax = 0.0f;
        float stamina = 0.0f, staminaMax = 0.0f;
        bool loaded = false;    // 3D loaded
        bool dead = false;
        bool bleedout = false;  // essential, and down
        bool inCombat = false;
        float distance = 0.0f;  // units from the player
        float bearing = 0.0f;   // degrees from where the camera looks, clockwise; 0 is straight ahead
        float secondsLeft = -1.0f;  // Summon: what's left of its summoning effect; -1 when it has no end
        Activity activity = Activity::None;
    };

    // A whole percent from a value and its maximum, clamped: 0 for anything that isn't a number.
    inline int Percent(float a_current, float a_maximum)
    {
        if (!std::isfinite(a_current) || !std::isfinite(a_maximum) || a_maximum <= 0.0f) return 0;
        return static_cast<int>(std::lround(100.0f * std::clamp(a_current / a_maximum, 0.0f, 1.0f)));
    }

    inline State StateOf(const Sample& a_sample)
    {
        if (a_sample.dead) return State::Fallen;
        if (!a_sample.loaded || !(a_sample.distance <= kAwayUnits)) return State::Away;
        if (a_sample.bleedout) return State::Down;
        return State::Active;
    }

    inline std::string_view StateKey(State a_state)
    {
        switch (a_state) {
        case State::Down: return "down";
        case State::Fallen: return "fallen";
        case State::Away: return "away";
        default: return "active";
        }
    }

    // A bearing in -180..180.
    inline float NormaliseBearing(float a_degrees)
    {
        if (!std::isfinite(a_degrees)) return 0.0f;
        float out = std::fmod(a_degrees, 360.0f);
        if (out > 180.0f) out -= 360.0f;
        if (out <= -180.0f) out += 360.0f;
        return out;
    }

    // Where a member is from where the camera looks, on the ground plane: degrees clockwise, 0 straight ahead, -90 to
    // the left, 180 behind. The game's X is east and Y north; a_forward is the camera's look direction (its node's +Y),
    // a_from the camera and a_to the member. Looking straight up or down, or standing on the camera: 0.
    inline float Bearing(float a_forwardX, float a_forwardY, float a_fromX, float a_fromY, float a_toX, float a_toY)
    {
        constexpr float kDegrees = 57.29578f;
        const float dx = a_toX - a_fromX;
        const float dy = a_toY - a_fromY;
        if (!std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(a_forwardX) || !std::isfinite(a_forwardY)) return 0.0f;
        if (std::fabs(a_forwardX) + std::fabs(a_forwardY) < 1e-4f || std::fabs(dx) + std::fabs(dy) < 1e-3f) return 0.0f;
        return NormaliseBearing((std::atan2(dx, dy) - std::atan2(a_forwardX, a_forwardY)) * kDegrees);
    }

    // Whether the arrow shows: past 15 m, or behind the camera (more than 90 degrees either way).
    inline bool ShowsDirection(const Sample& a_sample)
    {
        if (StateOf(a_sample) != State::Active && StateOf(a_sample) != State::Down) return false;
        return a_sample.distance > kDirectionUnits || std::fabs(NormaliseBearing(a_sample.bearing)) > 90.0f;
    }

    // The arrow's angle as the page draws it: 0 to 345 in 15-degree steps (0 up, clockwise).
    inline int ArrowDegrees(float a_bearing)
    {
        const float b = NormaliseBearing(a_bearing);
        int step = static_cast<int>(std::lround(b / kArrowStep)) * kArrowStep;
        step %= 360;
        if (step < 0) step += 360;
        return step;
    }

    inline int Metres(float a_units)
    {
        if (!std::isfinite(a_units) || a_units <= 0.0f) return 0;
        return static_cast<int>(std::lround(a_units / kUnitsPerMetre));
    }

    // ------------------------------------------------------------------ order --
    // Rows never move with vitals. With DFC: its slot order (GetMembers), then anyone else in the order they joined.
    // Without: the order they joined this session, then form ID.
    class JoinOrder
    {
    public:
        // Notes everyone present now; anyone already known keeps their place.
        void See(const std::vector<std::uint32_t>& a_present)
        {
            for (const auto id : a_present) {
                if (!_seen.contains(id)) _seen.emplace(id, _next++);
            }
        }
        // A new save starts over.
        void Clear()
        {
            _seen.clear();
            _next = 0;
        }
        [[nodiscard]] std::uint64_t Rank(std::uint32_t a_id) const
        {
            const auto it = _seen.find(a_id);
            return it == _seen.end() ? UINT64_MAX : it->second;
        }

    private:
        std::unordered_map<std::uint32_t, std::uint64_t> _seen;
        std::uint64_t _next = 0;
    };

    // The members' order: DFC's slots first, then join order, then form ID. Summons and mounts aren't sorted here; they
    // follow their owner.
    inline std::vector<std::uint32_t> Order(std::vector<std::uint32_t> a_members, const std::vector<std::uint32_t>& a_dfcSlots,
                                            const JoinOrder& a_joined)
    {
        std::unordered_map<std::uint32_t, std::size_t> slot;
        for (std::size_t i = 0; i < a_dfcSlots.size(); ++i) slot.try_emplace(a_dfcSlots[i], i);
        std::stable_sort(a_members.begin(), a_members.end(), [&](std::uint32_t a, std::uint32_t b) {
            const auto sa = slot.find(a), sb = slot.find(b);
            const bool ia = sa != slot.end(), ib = sb != slot.end();
            if (ia != ib) return ia;
            if (ia) return sa->second < sb->second;
            const auto ra = a_joined.Rank(a), rb = a_joined.Rank(b);
            if (ra != rb) return ra < rb;
            return a < b;
        });
        a_members.erase(std::unique(a_members.begin(), a_members.end()), a_members.end());
        return a_members;
    }

    // ------------------------------------------------------------------- size --
    enum class Size : std::uint8_t
    {
        Auto,
        Full,
        Compact,
        Minimal,
    };

    // Auto: Full up to 4 rows, Compact up to 8, Minimal past that.
    inline Size ChooseSize(Size a_setting, std::size_t a_rows)
    {
        if (a_setting != Size::Auto) return a_setting;
        if (a_rows <= 4) return Size::Full;
        if (a_rows <= 8) return Size::Compact;
        return Size::Minimal;
    }

    // One step smaller, for the hard limit; Minimal stays Minimal.
    inline Size Smaller(Size a_size)
    {
        switch (a_size) {
        case Size::Full: return Size::Compact;
        default: return Size::Minimal;
        }
    }

    inline std::string_view SizeKey(Size a_size)
    {
        switch (a_size) {
        case Size::Full: return "full";
        case Size::Compact: return "compact";
        case Size::Minimal: return "minimal";
        default: return "auto";
        }
    }

    // --------------------------------------------------------- the "+N more" fold --
    // A row the fold weighs: who, and whether they're in danger (down, or under the low-health threshold).
    struct FoldRow
    {
        std::uint32_t id = 0;
        bool danger = false;
    };

    struct Folded
    {
        std::vector<std::uint32_t> shown;   // in the order given, but for the danger rule's swaps
        std::vector<std::uint32_t> hidden;  // the "+N more", in the order given
    };

    // The first a_mostRows rows show and the rest fold away, except that a hidden member in danger takes the place of the
    // last visible member who isn't, so trouble never hides. Rows above the swapped one never move. With room for
    // everyone, nothing folds. a_mostRows below 1 counts as 1.
    inline Folded Fold(const std::vector<FoldRow>& a_rows, int a_mostRows)
    {
        Folded out;
        const auto cap = static_cast<std::size_t>((std::max)(1, a_mostRows));
        if (a_rows.size() <= cap) {
            for (const auto& row : a_rows) out.shown.push_back(row.id);
            return out;
        }
        std::vector<FoldRow> shown(a_rows.begin(), a_rows.begin() + static_cast<std::ptrdiff_t>(cap));
        std::vector<FoldRow> hidden(a_rows.begin() + static_cast<std::ptrdiff_t>(cap), a_rows.end());
        for (auto& waiting : hidden) {
            if (!waiting.danger) continue;
            // the last visible row that isn't in danger gives up its place
            for (auto it = shown.rbegin(); it != shown.rend(); ++it) {
                if (!it->danger) {
                    std::swap(*it, waiting);
                    break;
                }
            }
        }
        std::unordered_map<std::uint32_t, std::size_t> place;
        for (std::size_t i = 0; i < a_rows.size(); ++i) place.try_emplace(a_rows[i].id, i);
        // Both lists keep the party's order: the promoted rows sit where the rows they replaced were, in their own order.
        const auto byPlace = [&](const FoldRow& a, const FoldRow& b) { return place[a.id] < place[b.id]; };
        std::stable_sort(shown.begin(), shown.end(), byPlace);
        std::stable_sort(hidden.begin(), hidden.end(), byPlace);
        for (const auto& row : shown) out.shown.push_back(row.id);
        for (const auto& row : hidden) out.hidden.push_back(row.id);
        return out;
    }

    // A pip's colour band in the "+N more" line: 2 above 60%, 1 above 30%, 0 otherwise.
    inline int PipBand(int a_healthPercent) { return a_healthPercent > 60 ? 2 : a_healthPercent > 30 ? 1 : 0; }

    // -------------------------------------------------------- what the page gets --
    // One row as the page draws it, already rounded: equal rows draw the same, so they're never sent twice.
    struct Row
    {
        std::uint32_t id = 0;
        std::uint32_t owner = 0;
        Kind kind = Kind::Member;
        std::string name;
        int level = 0;
        int health = 0, magicka = 0, stamina = 0;  // whole percent
        State state = State::Active;
        Activity activity = Activity::None;
        bool inCombat = false;
        bool low = false;
        int arrow = -1;    // ArrowDegrees, or -1 for no arrow
        int metres = 0;    // with the arrow
        int secondsLeft = -1;  // Summon only
        // Filled by the game's side, not MakeRow: the face's picture ("portraits/<file>", or empty for the first letter)
        // and a number that changes when the picture under that name does; this fight's damage dealt (-1: no line),
        // kills and damage per second, with the Damage line on.
        std::string face;
        std::uint32_t faceVersion = 0;
        int dealt = -1;
        int kills = 0;
        int perSecond = 0;

        friend bool operator==(const Row&, const Row&) = default;
    };

    inline Row MakeRow(const Sample& a_sample, int a_lowPercent)
    {
        Row row;
        row.id = a_sample.id;
        row.owner = a_sample.owner;
        row.kind = a_sample.kind;
        row.name = a_sample.name;
        row.level = a_sample.level;
        row.state = StateOf(a_sample);
        row.activity = a_sample.activity;
        // Away members' vitals aren't live: they're never shown as if they were.
        if (row.state != State::Away) {
            row.health = row.state == State::Fallen ? 0 : Percent(a_sample.health, a_sample.healthMax);
            row.magicka = Percent(a_sample.magicka, a_sample.magickaMax);
            row.stamina = Percent(a_sample.stamina, a_sample.staminaMax);
            if (row.state == State::Down) row.health = 0;
            row.inCombat = a_sample.inCombat && row.state != State::Fallen;
            row.low = row.state == State::Active && row.health < a_lowPercent;
            if (ShowsDirection(a_sample)) {
                row.arrow = ArrowDegrees(a_sample.bearing);
                row.metres = Metres(a_sample.distance);
            }
        }
        if (row.kind == Kind::Summon && a_sample.secondsLeft >= 0.0f && std::isfinite(a_sample.secondsLeft)) {
            row.secondsLeft = static_cast<int>(std::ceil(a_sample.secondsLeft));
        }
        return row;
    }

    // In danger, for the fold and "When hurt": down, or under the threshold.
    inline bool PreventsIdle(const Row& a_row)
    {
        return a_row.state == State::Down || (a_row.state == State::Active && a_row.health <= 90);
    }

    inline bool InDanger(const Row& a_row) { return a_row.state == State::Down || a_row.low; }

    // What changed since the last send: rows that are new or differ, rows gone, and whether the order moved. An empty
    // Diff means nothing is sent.
    struct Diff
    {
        std::vector<Row> changed;
        std::vector<std::uint32_t> removed;
        bool reordered = false;

        [[nodiscard]] bool Empty() const { return changed.empty() && removed.empty() && !reordered; }
    };

    inline Diff Compare(const std::vector<Row>& a_before, const std::vector<Row>& a_now)
    {
        Diff diff;
        std::unordered_map<std::uint32_t, const Row*> old;
        for (const auto& row : a_before) old.emplace(row.id, &row);
        std::unordered_map<std::uint32_t, bool> present;
        for (const auto& row : a_now) {
            present.emplace(row.id, true);
            const auto it = old.find(row.id);
            if (it == old.end() || !(*it->second == row)) diff.changed.push_back(row);
        }
        for (const auto& row : a_before) {
            if (!present.contains(row.id)) diff.removed.push_back(row.id);
        }
        if (a_before.size() == a_now.size()) {
            for (std::size_t i = 0; i < a_now.size(); ++i) {
                if (a_before[i].id != a_now[i].id) {
                    diff.reordered = true;
                    break;
                }
            }
        } else {
            // a row added or removed moves the others only if the survivors' order changed
            std::vector<std::uint32_t> was, is;
            for (const auto& row : a_before) {
                if (present.contains(row.id)) was.push_back(row.id);
            }
            for (const auto& row : a_now) {
                if (old.contains(row.id)) is.push_back(row.id);
            }
            diff.reordered = was != is;
        }
        return diff;
    }

    // -------------------------------------------------------------------- faces --
    // Each Full row has one square face slot. Today it shows a still: the portrait the player chose, else the
    // automatic one, else the name's first letter (DovahHub's portraits/ folder, read as it is). DHUB-229 (the
    // previews team) adds live faces as one more source for the same slot. The HUD tells that source which members
    // want a face now, and how big the slot is drawn, so nothing renders a face nobody sees.
    inline constexpr float kFaceRem = 2.75f;  // the slot's side, in the theme kit's rem

    // The theme kit's rem in pixels (html.dv-scale: max(10px, min(.85vw, 1.675vh))).
    inline float RemPixels(float a_screenWidth, float a_screenHeight)
    {
        return (std::max)(10.0f, (std::min)(0.0085f * a_screenWidth, 0.01675f * a_screenHeight));
    }

    // The face slot's side in pixels at a_scale percent.
    inline int FacePixels(int a_scale, float a_screenWidth, float a_screenHeight)
    {
        return static_cast<int>(std::lround(kFaceRem * RemPixels(a_screenWidth, a_screenHeight) * static_cast<float>(a_scale) / 100.0f));
    }

    // Who wants a face drawn now: the rows on screen, when they're drawn Full (a_drawn is the size after Auto and the
    // hard limit) with Portraits on and the HUD showing. Compact and Minimal rows, the "+N more" line, a hidden or
    // switched-off HUD: none, so a live face costs nothing there.
    inline std::vector<std::uint32_t> FacesWanted(const std::vector<std::uint32_t>& a_shown, Size a_drawn, bool a_portraits, bool a_showing)
    {
        if (!a_showing || !a_portraits || a_drawn != Size::Full) return {};
        return a_shown;
    }

    // ---------------------------------------------------------------- placement --
    // Nine anchors, and an offset from the anchor as a fraction of the screen, so the HUD stays in its corner at any
    // resolution or aspect.
    enum class Anchor : std::uint8_t
    {
        TopLeft, Top, TopRight,
        Left, Centre, Right,
        BottomLeft, Bottom, BottomRight,
    };

    struct Placement
    {
        Anchor anchor = Anchor::TopLeft;
        // The default is where DHUB-201's strip has always sat (left: 2.5vw; top: 12vh), so nobody's HUD moves.
        float x = 0.025f;  // from the anchor, inwards, as a fraction of the screen's width
        float y = 0.12f;   // the same, of its height
        int scale = 100;   // percent

        friend bool operator==(const Placement&, const Placement&) = default;
    };

    inline constexpr int kScaleMin = 60;
    inline constexpr int kScaleMax = 160;

    struct Rect
    {
        float left = 0, top = 0, width = 0, height = 0;
    };

    // The anchor's horizontal and vertical share: 0 (left or top), 0.5 (centre) or 1 (right or bottom).
    inline std::pair<float, float> AnchorShare(Anchor a_anchor)
    {
        const int i = static_cast<int>(a_anchor);
        return { (i % 3) * 0.5f, (i / 3) * 0.5f };
    }

    // Where the HUD sits on a screen, its size already scaled: kept wholly on screen whatever the saved offset says.
    inline Rect Place(const Placement& a_place, float a_cardWidth, float a_cardHeight, float a_screenWidth, float a_screenHeight)
    {
        const auto [sx, sy] = AnchorShare(a_place.anchor);
        // inwards from the anchor: a right anchor's offset moves left, a centre anchor's moves right or down
        const float dirX = sx == 1.0f ? -1.0f : 1.0f;
        const float dirY = sy == 1.0f ? -1.0f : 1.0f;
        Rect r;
        r.width = (std::min)(a_cardWidth, a_screenWidth);
        r.height = (std::min)(a_cardHeight, a_screenHeight);
        r.left = sx * a_screenWidth - sx * r.width + dirX * a_place.x * a_screenWidth;
        r.top = sy * a_screenHeight - sy * r.height + dirY * a_place.y * a_screenHeight;
        r.left = std::clamp(r.left, 0.0f, a_screenWidth - r.width);
        r.top = std::clamp(r.top, 0.0f, a_screenHeight - r.height);
        return r;
    }

    // The placement edit mode saves for the HUD the player left at a_rect: the anchor nearest the HUD's centre (by
    // thirds of the screen), and the offset from it.
    inline Placement FromRect(const Rect& a_rect, float a_screenWidth, float a_screenHeight, int a_scale)
    {
        Placement p;
        p.scale = std::clamp(a_scale, kScaleMin, kScaleMax);
        if (a_screenWidth <= 0 || a_screenHeight <= 0) return p;
        const float cx = (a_rect.left + a_rect.width / 2) / a_screenWidth;
        const float cy = (a_rect.top + a_rect.height / 2) / a_screenHeight;
        const int col = cx < 1.0f / 3 ? 0 : cx < 2.0f / 3 ? 1 : 2;
        const int row = cy < 1.0f / 3 ? 0 : cy < 2.0f / 3 ? 1 : 2;
        p.anchor = static_cast<Anchor>(row * 3 + col);
        const auto [sx, sy] = AnchorShare(p.anchor);
        const float dirX = sx == 1.0f ? -1.0f : 1.0f;
        const float dirY = sy == 1.0f ? -1.0f : 1.0f;
        p.x = (a_rect.left - (sx * a_screenWidth - sx * a_rect.width)) * dirX / a_screenWidth;
        p.y = (a_rect.top - (sy * a_screenHeight - sy * a_rect.height)) * dirY / a_screenHeight;
        return p;
    }

    // The eight presets edit mode cycles through (X on a pad, Tab on a keyboard), in that order.
    inline const std::vector<std::pair<std::string_view, Placement>>& Presets()
    {
        static const std::vector<std::pair<std::string_view, Placement>> presets{
            { "topLeft", { Anchor::TopLeft, 0.025f, 0.12f, 100 } },
            { "underCompass", { Anchor::Top, 0.0f, 0.085f, 100 } },
            { "topRight", { Anchor::TopRight, 0.025f, 0.12f, 100 } },
            { "rightMiddle", { Anchor::Right, 0.025f, 0.0f, 100 } },
            { "bottomRight", { Anchor::BottomRight, 0.025f, 0.12f, 100 } },
            { "aboveBars", { Anchor::Bottom, 0.0f, 0.105f, 100 } },
            { "bottomLeft", { Anchor::BottomLeft, 0.025f, 0.12f, 100 } },
            { "leftMiddle", { Anchor::Left, 0.025f, 0.0f, 100 } },
        };
        return presets;
    }

    // ------------------------------------------------------------- when it shows --
    enum class Show : std::uint8_t
    {
        Always,
        InCombat,
        WhenHurt,
        InCombatOrHurt,
    };

    inline std::string_view ShowKey(Show a_show)
    {
        switch (a_show) {
        case Show::InCombat: return "combat";
        case Show::WhenHurt: return "hurt";
        case Show::InCombatOrHurt: return "combatOrHurt";
        default: return "always";
        }
    }

    inline constexpr double kCombatShowDelay = 1.0;   // a fight shows the HUD a second in
    inline constexpr double kCombatLinger = 5.0;      // and keeps it 5 seconds after

    // Whether the HUD is wanted on screen now, by the Show setting, from the party's fight and hurt state. It keeps its
    // own times; a_now is seconds on any steady clock. The hide rules (menus, loading, DovahHub open) are the game's
    // side's and come on top.
    class Visibility
    {
    public:
        bool Update(Show a_show, bool a_anyInCombat, bool a_anyHurt, double a_now)
        {
            if (a_anyInCombat) {
                if (!_combatSince) _combatSince = a_now;
                _combatEnded.reset();
                // a fight shows the HUD once it has lasted a second; a moment's break in it doesn't start that over
                if (a_now - *_combatSince >= kCombatShowDelay) _fight = true;
            } else {
                if (_combatSince) _combatEnded = a_now;
                _combatSince.reset();
                if (_combatEnded && a_now - *_combatEnded >= kCombatLinger) {
                    _fight = false;
                    _combatEnded.reset();
                }
            }
            switch (a_show) {
            case Show::InCombat: return _fight;
            case Show::WhenHurt: return a_anyHurt;
            case Show::InCombatOrHurt: return _fight || a_anyHurt;
            default: return true;
            }
        }
        // A load, a new game, the HUD turned off: no fight carries over.
        void Reset()
        {
            _combatSince.reset();
            _combatEnded.reset();
            _fight = false;
        }

    private:
        std::optional<double> _combatSince;
        std::optional<double> _combatEnded;
        bool _fight = false;
    };

    // ------------------------------------------------------ damage per second --
    // A member's damage dealt (Damage's running total) sampled each poll; per second over the last 10 seconds. The fight's
    // own numbers are the difference from when it started.
    class DamageWindow
    {
    public:
        static constexpr double kSeconds = 10.0;

        void Add(double a_now, double a_dealtTotal)
        {
            if (!std::isfinite(a_dealtTotal)) return;
            // a total that went down means Damage started over (a load): start over too
            if (!_samples.empty() && a_dealtTotal < _samples.back().second) _samples.clear();
            _samples.emplace_back(a_now, a_dealtTotal);
            while (_samples.size() > 1 && a_now - _samples.front().first > kSeconds) _samples.pop_front();
        }
        [[nodiscard]] int PerSecond() const
        {
            if (_samples.size() < 2) return 0;
            const double dealt = _samples.back().second - _samples.front().second;
            return static_cast<int>(std::lround((std::max)(0.0, dealt) / kSeconds));
        }
        void Clear() { _samples.clear(); }

    private:
        std::deque<std::pair<double, double>> _samples;
    };

    // ----------------------------------------------------------------- settings --
    // The [CompanionHUD] section of DovahHub.ini. Global, not per save. Its on/off switch stays where DHUB-201 put it,
    // [People] CompanionHUD, which Settings.inc reads and writes; this section is only how it looks and what it shows.
    inline constexpr std::string_view kSection = "CompanionHUD";
    struct Settings
    {
        Placement place;
        bool horizontal = false;
        int opacity = 90;           // 30 to 100
        Show show = Show::Always;
        bool fadeIdle = false;
        bool showSelf = false;
        bool summons = true;
        bool mounts = true;
        bool away = true;
        Size size = Size::Auto;
        int mostRows = 8;           // 3 to 12
        bool portraits = true;
        bool level = true;
        bool combatState = true;
        bool lowWarning = true;
        int lowPercent = 25;        // 10 to 50
        bool direction = true;
        bool damageLine = true;
        int key = 0;                // the show or hide key's scan code; 0: none

        friend bool operator==(const Settings&, const Settings&) = default;
    };

    namespace Detail
    {
        inline std::string_view Trim(std::string_view a_text)
        {
            while (!a_text.empty() && (a_text.front() == ' ' || a_text.front() == '\t' || a_text.front() == '\r')) a_text.remove_prefix(1);
            while (!a_text.empty() && (a_text.back() == ' ' || a_text.back() == '\t' || a_text.back() == '\r')) a_text.remove_suffix(1);
            return a_text;
        }
        inline std::optional<bool> Bool(std::string_view a_value)
        {
            if (a_value == "true" || a_value == "1") return true;
            if (a_value == "false" || a_value == "0") return false;
            return std::nullopt;
        }
        inline std::optional<double> Number(std::string_view a_value)
        {
            if (a_value.empty() || a_value.size() > 32) return std::nullopt;
            std::string text(a_value);
            char* end = nullptr;
            const double value = std::strtod(text.c_str(), &end);
            if (!end || *end != '\0' || !std::isfinite(value)) return std::nullopt;
            return value;
        }
        inline constexpr std::string_view kAnchors[] = { "topLeft", "top", "topRight", "left", "centre", "right", "bottomLeft", "bottom", "bottomRight" };
    }

    inline std::string_view AnchorKey(Anchor a_anchor) { return Detail::kAnchors[static_cast<int>(a_anchor)]; }

    // One key of the section into a_settings. Returns false for a key the section doesn't have, so DovahHub.ini's
    // reader can say so; a known key with a wrong value keeps its default and is named in a_bad.
    inline bool ReadSetting(Settings& s, std::string_view key, std::string_view value, std::vector<std::string>* a_bad = nullptr)
    {
        using namespace Detail;
        const auto bad = [&](std::string_view k) { if (a_bad) a_bad->emplace_back(k); };
        const auto flag = [&](std::string_view key, std::string_view value, bool& out) {
            if (const auto v = Bool(value)) out = *v; else bad(key);
        };
        const auto whole = [&](std::string_view key, std::string_view value, int& out, int lo, int hi) {
            if (const auto v = Number(value); v && *v >= lo && *v <= hi) out = static_cast<int>(std::lround(*v)); else bad(key);
        };
        // an offset: a centre anchor's goes either way, so -1 to 1
        const auto fraction = [&](std::string_view key, std::string_view value, float& out) {
            if (const auto v = Number(value); v && *v >= -1.0 && *v <= 1.0) out = static_cast<float>(*v); else bad(key);
        };
        {
            if (key == "Anchor") {
                const auto* found = std::find(std::begin(kAnchors), std::end(kAnchors), value);
                if (found != std::end(kAnchors)) s.place.anchor = static_cast<Anchor>(found - std::begin(kAnchors)); else bad(key);
            } else if (key == "OffsetX") fraction(key, value, s.place.x);
            else if (key == "OffsetY") fraction(key, value, s.place.y);
            else if (key == "Scale") whole(key, value, s.place.scale, kScaleMin, kScaleMax);
            else if (key == "Layout") {
                if (value == "vertical") s.horizontal = false; else if (value == "horizontal") s.horizontal = true; else bad(key);
            } else if (key == "Opacity") whole(key, value, s.opacity, 30, 100);
            else if (key == "Show") {
                if (value == "always") s.show = Show::Always;
                else if (value == "combat") s.show = Show::InCombat;
                else if (value == "hurt") s.show = Show::WhenHurt;
                else if (value == "combatOrHurt") s.show = Show::InCombatOrHurt;
                else bad(key);
            } else if (key == "FadeWhenIdle") flag(key, value, s.fadeIdle);
            else if (key == "ShowYourself") flag(key, value, s.showSelf);
            else if (key == "Summons") flag(key, value, s.summons);
            else if (key == "Mounts") flag(key, value, s.mounts);
            else if (key == "AwayMembers") flag(key, value, s.away);
            else if (key == "Size") {
                if (value == "auto") s.size = Size::Auto;
                else if (value == "full") s.size = Size::Full;
                else if (value == "compact") s.size = Size::Compact;
                else if (value == "minimal") s.size = Size::Minimal;
                else bad(key);
            } else if (key == "MostRows") whole(key, value, s.mostRows, 3, 12);
            else if (key == "Portraits") flag(key, value, s.portraits);
            else if (key == "Level") flag(key, value, s.level);
            else if (key == "CombatState") flag(key, value, s.combatState);
            else if (key == "LowHealthWarning") flag(key, value, s.lowWarning);
            else if (key == "LowHealthPercent") whole(key, value, s.lowPercent, 10, 50);
            else if (key == "Direction") flag(key, value, s.direction);
            else if (key == "DamageLine") flag(key, value, s.damageLine);
            else if (key == "Key") whole(key, value, s.key, 0, 255);
            else return false;
        }
        return true;
    }

    // DovahHub.ini's text into Settings: only the lines under [CompanionHUD] count, so a key of the same name in
    // another section (DovahHub.ini's reader matches keys by name alone) never moves the HUD.
    inline Settings ReadSettings(std::string_view a_text, std::vector<std::string>* a_bad = nullptr)
    {
        using namespace Detail;
        Settings s;
        bool inSection = false;
        while (!a_text.empty()) {
            const auto end = a_text.find('\n');
            auto line = Trim(a_text.substr(0, end));
            a_text = end == std::string_view::npos ? std::string_view{} : a_text.substr(end + 1);
            if (line.empty() || line.front() == ';' || line.front() == '#') continue;
            if (line.front() == '[') {
                const auto close = line.find(']');
                inSection = close != std::string_view::npos && Trim(line.substr(1, close - 1)) == kSection;
                continue;
            }
            const auto eq = line.find('=');
            if (!inSection || eq == std::string_view::npos) continue;
            ReadSetting(s, Trim(line.substr(0, eq)), Trim(line.substr(eq + 1)), a_bad);
        }
        return s;
    }

    inline std::string WriteSettings(const Settings& a_settings)
    {
        const auto b = [](bool v) { return v ? "true" : "false"; };
        const auto f = [](float v) {
            char text[32];
            std::snprintf(text, sizeof(text), "%.4f", static_cast<double>(v));
            return std::string(text);
        };
        std::string out = "[" + std::string(kSection) + "]\n";
        out += "; Where the party card sits: an anchor (topLeft, top, topRight, left, centre, right, bottomLeft, bottom,\n";
        out += "; bottomRight), and how far in from it, as a fraction of the screen. Settings > People > Party card >\n";
        out += "; Move and size sets these. Its on/off switch is CompanionHUD under [People].\n";
        out += "Anchor=" + std::string(AnchorKey(a_settings.place.anchor)) + '\n';
        out += "OffsetX=" + f(a_settings.place.x) + '\n';
        out += "OffsetY=" + f(a_settings.place.y) + '\n';
        out += "; Scale in percent, 60 to 160\n";
        out += "Scale=" + std::to_string(a_settings.place.scale) + '\n';
        out += "; vertical or horizontal\n";
        out += std::string("Layout=") + (a_settings.horizontal ? "horizontal" : "vertical") + '\n';
        out += "; The panel's opacity in percent, 30 to 100\n";
        out += "Opacity=" + std::to_string(a_settings.opacity) + '\n';
        out += "; always, combat, hurt or combatOrHurt\n";
        out += "Show=" + std::string(ShowKey(a_settings.show)) + '\n';
        out += std::string("FadeWhenIdle=") + b(a_settings.fadeIdle) + '\n';
        out += std::string("ShowYourself=") + b(a_settings.showSelf) + '\n';
        out += std::string("Summons=") + b(a_settings.summons) + '\n';
        out += std::string("Mounts=") + b(a_settings.mounts) + '\n';
        out += std::string("AwayMembers=") + b(a_settings.away) + '\n';
        out += "; auto, full, compact or minimal\n";
        out += "Size=" + std::string(SizeKey(a_settings.size)) + '\n';
        out += "; 3 to 12; the rest fold into \"+N more\"\n";
        out += "MostRows=" + std::to_string(a_settings.mostRows) + '\n';
        out += std::string("Portraits=") + b(a_settings.portraits) + '\n';
        out += std::string("Level=") + b(a_settings.level) + '\n';
        out += std::string("CombatState=") + b(a_settings.combatState) + '\n';
        out += std::string("LowHealthWarning=") + b(a_settings.lowWarning) + '\n';
        out += "; 10 to 50\n";
        out += "LowHealthPercent=" + std::to_string(a_settings.lowPercent) + '\n';
        out += std::string("Direction=") + b(a_settings.direction) + '\n';
        out += std::string("DamageLine=") + b(a_settings.damageLine) + '\n';
        out += "; the keyboard key that shows or hides it (held for a second: Move and size), as a scan code; 0 for none\n";
        out += "Key=" + std::to_string(a_settings.key) + '\n';
        return out;
    }
}
