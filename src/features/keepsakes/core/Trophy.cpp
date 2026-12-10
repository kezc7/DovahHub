#include "core/Trophy.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "core/CoSave.h"

namespace keepsakes::trophy
{
    std::string_view FamilyOfRace(std::string_view a_race)
    {
        // Skyrim, Dawnguard and Dragonborn's races, read with tools/esp/scan_plugin.py
        static constexpr std::array<std::pair<std::string_view, std::string_view>, 34> kRaces{ {
            { "BearBlackRace", "bear" }, { "BearBrownRace", "bear" }, { "BearSnowRace", "snowBear" },
            { "SabreCatRace", "sabreCat" }, { "SabreCatSnowyRace", "sabreCat" }, { "DLC1SabreCatGlowRace", "sabreCat" },
            { "WolfRace", "wolf" },
            { "TrollRace", "troll" }, { "DLC1TrollRaceArmored", "troll" }, { "TrollFrostRace", "frostTroll" }, { "DLC1TrollFrostRaceArmored", "frostTroll" },
            { "MammothRace", "mammoth" }, { "GiantRace", "giant" }, { "C00GiantOutsideWhiterunRace", "giant" },
            { "DragonRace", "dragon" }, { "UndeadDragonRace", "dragon" }, { "DLC1UndeadDragonRace", "dragon" }, { "DragonBlackRace", "dragon" },
            { "DLC2DragonBlackRace", "dragon" },
            { "DragonPriestRace", "dragonPriest" }, { "DLC2AcolyteDragonPriestRace", "dragonPriest" },
            { "DwarvenSphereRace", "dwemer" }, { "DwarvenCenturionRace", "dwemer" }, { "DwarvenSpiderRace", "dwemer" },
            { "FrostbiteSpiderRace", "frostbiteSpider" }, { "FrostbiteSpiderRaceLarge", "frostbiteSpider" }, { "FrostbiteSpiderRaceGiant", "frostbiteSpider" },
            { "ChaurusRace", "chaurus" }, { "ChaurusReaperRace", "chaurus" }, { "DLC1ChaurusHunterRace", "chaurus" }, { "DLC1_BF_ChaurusRace", "chaurus" },
            { "HorkerRace", "horker" }, { "SlaughterfishRace", "slaughterfish" }, { "MudcrabRace", "mudcrab" },
        } };
        for (const auto& [race, family] : kRaces)
            if (race == a_race) return family;
        if (a_race == "DLC2MudcrabSolstheimRace") return "mudcrab";
        return {};
    }

    Display DisplayFor(std::string_view a_family)
    {
        // DKS-44: each piece's bounds in its own axes, measured from the game's own meshes with every node's transform
        // (the Hearthfire figures face +Y and stand on their origin; the replacers in a large modlist kept the same axes)
        constexpr float kQuarter = 1.5707963f;
        // Hearthfire's figures, each on the pedestal its feet fit (the large one is 161 x 99, the small 82 x 89)
        if (a_family == "bear") return { Hang::Plinth, { -49.7f, -38.6f, -1.6f, 68.5f, 77.4f, 183.7f }, 0, true };
        if (a_family == "snowBear") return { Hang::Plinth, { -69.7f, -39.1f, -2.4f, 94.1f, 53.1f, 99.5f }, 0, true };
        if (a_family == "sabreCat") return { Hang::Plinth, { -94.4f, -42.1f, -2.8f, 98.0f, 45.9f, 92.4f }, 0, true };
        if (a_family == "wolf") return { Hang::Plinth, { -53.3f, -38.3f, -0.9f, 62.6f, 59.2f, 61.6f }, 0, true };
        if (a_family == "troll") return { Hang::Plinth, { -56.1f, -44.2f, -1.5f, 54.3f, 43.1f, 173.1f }, 0, false };
        if (a_family == "frostTroll") return { Hang::Plinth, { -100.9f, -28.4f, -1.4f, 63.3f, 71.2f, 185.6f }, 0, true };
        if (a_family == "dwemer") return { Hang::Plinth, { -54.9f, -48.4f, -1.2f, 56.6f, 72.5f, 165.3f }, 0, false };
        if (a_family == "frostbiteSpider") return { Hang::Plinth, { -57.2f, -50.3f, -2.7f, 61.6f, 58.1f, 85.7f }, 0, true };
        if (a_family == "chaurus") return { Hang::Plinth, { -53.8f, -39.0f, -2.0f, 65.1f, 60.8f, 65.1f }, 0, true };
        if (a_family == "horker") return { Hang::Plinth, { -96.7f, -59.5f, -2.9f, 90.2f, 60.1f, 83.2f }, 0, true };
        if (a_family == "slaughterfish") return { Hang::Plinth, { -29.8f, -47.7f, -1.7f, 34.5f, 38.5f, 82.9f }, 0, false };
        if (a_family == "mudcrab") return { Hang::Plinth, { -37.8f, -32.0f, -1.8f, 43.3f, 41.6f, 63.6f }, 0, false };
        // the skulls: the dragon's snout is its own +X (its horns -X, its jaw underneath), turned a quarter to face out;
        // the mammoth's tusks already point +Y
        if (a_family == "dragon") return { Hang::Plaque, { -105.3f, -44.3f, -4.3f, 66.1f, 41.7f, 83.0f }, -kQuarter };
        if (a_family == "mammoth") return { Hang::Plaque, { -69.6f, -112.0f, -97.7f, 69.7f, 99.6f, 103.6f }, 0 };
        // a dragon priest mask (the steel one's ground model; the others are the same size) faces +Y
        if (a_family == "dragonPriest") return { Hang::MaskMount, { -5.6f, 3.7f, 0.1f, 5.6f, 11.3f, 17.9f }, 0 };
        // the giant's club: its length is its own +Y, the butt at -25, the head from 92 to 113; turned a quarter so it
        // lies along the wall, its shaft centred at 35 so both cradles hold it where its underside is level (-4.1)
        if (a_family == "giant") return { Hang::ClubMount, { -9.7f, -25.2f, -20.2f, 9.4f, 113.4f, 20.3f }, -kQuarter, false, 35.0f };
        return {};
    }

    Box Turned(const Box& a_box, float a_yaw)
    {
        // the game's heading: a piece's own +Y goes to (sin, cos), its own +X to (cos, -sin)
        const float c = std::cos(a_yaw), s = std::sin(a_yaw);
        Box out{ 1e9f, 1e9f, a_box.z1, -1e9f, -1e9f, a_box.z2 };
        for (const float x : { a_box.x1, a_box.x2 })
            for (const float y : { a_box.y1, a_box.y2 }) {
                const float across = x * c + y * s, forward = -x * s + y * c;
                out.x1 = std::min(out.x1, across), out.x2 = std::max(out.x2, across);
                out.y1 = std::min(out.y1, forward), out.y2 = std::max(out.y2, forward);
            }
        // a quarter turn is exact: no rounding left in a face that should lie on the plaque
        for (float* v : { &out.x1, &out.y1, &out.x2, &out.y2 }) *v = std::round(*v * 100.0f) / 100.0f;
        return out;
    }

    Layout LayoutFor(std::string_view a_family, float a_aimUp)
    {
        const auto d = DisplayFor(a_family);
        const auto turned = Turned(d.box, d.yaw);
        Layout l;
        l.hang = d.hang;
        l.yaw = d.yaw;
        switch (d.hang) {
        case Hang::Plinth: {
            // the pedestal at the foot of the wall, its top at its origin; far enough out that neither it nor the figure
            // touches the wall; the figure's lowest point on its top; the plaque above, centred over both
            const auto& pedestal = d.large ? parts::kLargePedestal : parts::kSmallPedestal;
            const float out = std::max(-pedestal.y1, -turned.y1) + 2.0f;
            const float top = -pedestal.z1;
            l.large = d.large;
            l.stand = { 0, out, top };
            l.piece = { 0, out, top - d.box.z1 };
            l.plaque = { 0, 0, std::clamp(top + (d.box.z2 - d.box.z1) + 30.0f, 120.0f, 230.0f) };
            break;
        }
        case Hang::Plaque: {
            // the plaque sized to the skull's face as seen from the room, the skull centred on it, its back against it
            const float width = turned.x2 - turned.x1, height = turned.z2 - turned.z1;
            l.plaqueScale = std::max(1.0f, 0.8f * std::max(width / (2 * parts::kPlaqueHalfWidth), height / (2 * parts::kPlaqueHalfHeight)));
            const float lowest = std::max(130.0f, height / 2 + 40.0f);
            const float middle = std::clamp(a_aimUp, lowest, std::max(170.0f, lowest));
            l.plaque = { 0, 0, middle };
            l.piece = { -(turned.x1 + turned.x2) / 2, parts::kPlaqueDepth * l.plaqueScale - turned.y1, middle - (turned.z1 + turned.z2) / 2 };
            break;
        }
        case Hang::MaskMount: {
            const float middle = std::clamp(a_aimUp, 130.0f, 170.0f);
            l.stand = { 0, 0, middle };
            l.piece = { -(turned.x1 + turned.x2) / 2, parts::kMaskPadFront - turned.y1, middle + parts::kMaskChinTop - turned.z1 };
            l.plaque = { 0, 0, middle + 52.0f };
            break;
        }
        case Hang::ClubMount: {
            // its own +Y runs across the wall after the turn (-Y to +across for a turn of -90 degrees), its own +X out
            const float middle = std::clamp(a_aimUp, 130.0f, 170.0f);
            l.stand = { 0, 0, middle };
            l.piece = { d.along, parts::kCradleOut, middle + parts::kCradleSeat - parts::kClubUnderside };
            l.plaque = { 0, 0, middle + 40.0f };
            break;
        }
        }
        return l;
    }

    std::optional<Box> Footprint(std::string_view a_family)
    {
        const auto d = DisplayFor(a_family);
        if (d.hang != Hang::Plinth) return std::nullopt;
        const auto  l = LayoutFor(a_family, 150.0f);
        const auto& pedestal = l.large ? parts::kLargePedestal : parts::kSmallPedestal;
        return Box{ l.stand.across + pedestal.x1, l.stand.out + pedestal.y1, l.stand.up + pedestal.z1, l.stand.across + pedestal.x2, l.stand.out + pedestal.y2,
            l.stand.up + pedestal.z2 };
    }

    std::string_view Credited(const Credit& a_credit)
    {
        if (a_credit.byPlayer) return {};
        if (!a_credit.byTeammate) return "someone else's kill";
        // DovahDamage's numbers when there are any, else the player's own count of hits
        if (a_credit.playerDamage >= 0 && a_credit.health > 0)
            return a_credit.playerDamage >= kAssistShare * a_credit.health ? std::string_view{} : "a teammate's kill, the player did too little of it";
        return a_credit.playerHits >= kAssistHits ? std::string_view{} : "a teammate's kill, the player hit it too few times";
    }

    std::string CleanInscription(std::string_view a_text)
    {
        std::string out;
        std::size_t characters = 0;
        bool        space = false;
        for (std::size_t i = 0; i < a_text.size();) {
            const auto c = static_cast<unsigned char>(a_text[i]);
            // the length of this UTF-8 character; a broken one is dropped a byte at a time
            const std::size_t length = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
            if (length == 0 || i + length > a_text.size()) {
                ++i;
                continue;
            }
            bool whole = true;
            for (std::size_t k = 1; k < length; ++k)
                if ((static_cast<unsigned char>(a_text[i + k]) & 0xC0) != 0x80) whole = false;
            if (!whole) {
                ++i;
                continue;
            }
            if (length == 1 && (c < 0x20 || c == 0x7F || c == ' ')) {
                space = space || c == ' ' || c == '\t' || c == '\n' || c == '\r';
                ++i;
                continue;
            }
            if (space && !out.empty()) {
                if (characters + 1 >= kInscription) break;
                out += ' ';
                ++characters;
            }
            space = false;
            if (characters >= kInscription) break;
            out.append(a_text.substr(i, length));
            ++characters;
            i += length;
        }
        return out;
    }

    bool Table::Superseded(const Record& a_record) const
    {
        if (a_record.Mounted() || a_record.pinned) return false;
        return std::ranges::any_of(_records, [&](const Record& r) { return r.id != a_record.id && r.family == a_record.family && r.level > a_record.level; });
    }

    std::vector<const Record*> Table::HallOfFame(bool a_withHidden) const
    {
        std::vector<const Record*> out;
        for (auto it = _records.rbegin(); it != _records.rend(); ++it)
            if (a_withHidden || !it->hidden) out.push_back(&*it);
        std::ranges::stable_partition(out, [](const Record* r) { return r->pinned; });
        return out;
    }

    std::string Table::Judge(const Kill& a_kill)
    {
        // a raised one counts for nothing, not even towards the family's best
        if (a_kill.family.empty() || a_kill.raised) return {};
        const auto before = Best(a_kill.family);
        auto&      best = _best[a_kill.family];
        best = std::max(best, std::max<std::uint32_t>(a_kill.level, 1));
        if (before == 0) return "first";
        if (a_kill.legendary) return "legendary";
        if (a_kill.level > before) return "higher";
        if (a_kill.biggestHit) return "biggestHit";
        return {};
    }

    Record& Table::Add(Record a_record)
    {
        a_record.id = _nextId++;
        _records.push_back(std::move(a_record));
        return _records.back();
    }

    Record* Table::Find(std::uint32_t a_id)
    {
        const auto it = std::ranges::find(_records, a_id, &Record::id);
        return it == _records.end() ? nullptr : &*it;
    }

    const Record* Table::Find(std::uint32_t a_id) const
    {
        const auto it = std::ranges::find(_records, a_id, &Record::id);
        return it == _records.end() ? nullptr : &*it;
    }

    Record* Table::ByPlaced(std::uint32_t a_placed)
    {
        if (!a_placed) return nullptr;
        const auto it = std::ranges::find_if(_records, [&](const Record& r) { return r.plaque == a_placed || r.piece == a_placed || r.mount == a_placed; });
        return it == _records.end() ? nullptr : &*it;
    }

    std::uint32_t Table::Best(std::string_view a_family) const
    {
        const auto it = _best.find(a_family);
        return it == _best.end() ? 0 : it->second;
    }

    void Table::Seed(std::string_view a_family, std::uint32_t a_level)
    {
        if (a_family.empty()) return;
        auto& best = _best[std::string(a_family)];
        best = std::max(best, std::max<std::uint32_t>(a_level, 1));
    }

    void Table::Clear()
    {
        _records.clear();
        _best.clear();
        _nextId = 1;
        _seeded = false;
    }

    std::vector<std::uint8_t> Table::Write() const
    {
        cosave::Writer w;
        w.U32(_nextId);
        w.U8(_seeded ? 1 : 0);
        w.U32(static_cast<std::uint32_t>(_best.size()));
        for (const auto& [family, level] : _best) {
            w.Str(family);
            w.U32(level);
        }
        w.U32(static_cast<std::uint32_t>(_records.size()));
        for (const auto& r : _records) {
            w.U32(r.id);
            w.Str(r.family);
            w.Str(r.name);
            w.Str(r.race);
            w.U32(r.level);
            w.Str(r.place);
            w.Str(r.cell);
            w.F64(r.days);
            w.Str(r.reason);
            w.Str(r.blow);
            w.F64(r.damageTaken);
            w.U32(r.hitsTaken);
            w.F64(r.fightSeconds);
            w.Str(r.mask);
            w.Str(r.home);
            w.Str(r.homeCell);
            w.U32(r.plaque);
            w.U32(r.piece);
            w.U32(r.mount);
            w.Str(r.finisher);
            w.Str(r.inscription);
            w.U8(static_cast<std::uint8_t>((r.pinned ? 1 : 0) | (r.hidden ? 2 : 0)));
        }
        return w.Bytes();
    }

    bool Table::Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version == 0 || a_version > kVersion) return false;
        cosave::Reader r(a_bytes);
        Table          t;
        std::uint8_t   seeded = 0;
        std::uint32_t  families = 0, count = 0;
        if (!r.U32(t._nextId) || !r.U8(seeded) || !r.U32(families) || families > 1000) return false;
        t._seeded = seeded != 0;
        for (std::uint32_t i = 0; i < families; ++i) {
            std::string   family;
            std::uint32_t level;
            if (!r.Str(family) || !r.U32(level)) return false;
            t._best[family] = level;
        }
        if (!r.U32(count) || count > 100000) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            Record x;
            if (!r.U32(x.id) || !r.Str(x.family) || !r.Str(x.name) || !r.Str(x.race) || !r.U32(x.level) || !r.Str(x.place) || !r.Str(x.cell) ||
                !r.F64(x.days) || !r.Str(x.reason) || !r.Str(x.blow) || !r.F64(x.damageTaken) || !r.U32(x.hitsTaken) || !r.F64(x.fightSeconds) ||
                !r.Str(x.mask) || !r.Str(x.home) || !r.Str(x.homeCell) || !r.U32(x.plaque) || !r.U32(x.piece) || !r.U32(x.mount))
                return false;
            if (a_version >= 2) {
                std::uint8_t flags = 0;
                if (!r.Str(x.finisher) || !r.Str(x.inscription) || !r.U8(flags)) return false;
                x.pinned = (flags & 1) != 0;
                x.hidden = (flags & 2) != 0;
            }
            t._nextId = std::max(t._nextId, x.id + 1);
            t._records.push_back(std::move(x));
        }
        *this = std::move(t);
        return true;
    }
}
