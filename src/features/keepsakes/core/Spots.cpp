#include "core/Spots.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "core/Json.h"
#include "core/texture/Parchment.h"

namespace keepsakes::spots
{
    using json::Value;

    std::string Spot::Id() const
    {
        return std::format("{}@{}{}{:.0f},{:.0f},{:.0f}", hold, world, cell, std::round(x / 8) * 8, std::round(y / 8) * 8, std::round(z / 8) * 8);
    }

    std::uint32_t Spot::Number() const
    {
        const auto h = texture::Hash(Id());
        return static_cast<std::uint32_t>(std::stoull(h.substr(8), nullptr, 16)) | 1u;  // never 0
    }

    std::vector<Spot> Parse(std::string_view a_json, std::string* a_error)
    {
        const auto fail = [&](const char* a_why) {
            if (a_error) *a_error = a_why;
            return std::vector<Spot>{};
        };
        const auto doc = json::Parse(a_json);
        if (!doc || !doc->IsObject()) return fail("not JSON");
        if ((*doc)["version"].AsNumber() != 1) return fail("an unknown version");
        const auto& list = (*doc)["spots"];
        if (!list.IsArray()) return fail("no spots list");
        std::vector<Spot> out;
        for (const auto& item : list.Items()) {
            Spot s;
            const auto str = [&](const char* a_key) { return item[a_key].IsString() ? item[a_key].AsString() : std::string(); };
            s.hold = str("hold");
            s.kind = str("kind");
            s.world = str("world");
            s.cell = str("cell");
            s.door = str("door");
            s.x = static_cast<float>(item["x"].AsNumber());
            s.y = static_cast<float>(item["y"].AsNumber());
            s.z = static_cast<float>(item["z"].AsNumber());
            s.heading = static_cast<float>(item["heading"].AsNumber());
            s.approx = item["approx"].AsBool(true);
            if (s.hold.empty() || (s.world.empty() && s.cell.empty()) || !item["x"].IsNumber() || !item["y"].IsNumber() || !item["z"].IsNumber()) continue;
            out.push_back(std::move(s));
        }
        if (a_error) a_error->clear();
        return out;
    }

    std::string AppendMarked(std::string_view a_existing, const Spot& a_spot)
    {
        auto doc = json::Parse(a_existing);
        if (!doc || !doc->IsObject() || !(*doc)["spots"].IsArray()) {
            doc = Value::Obj();
            doc->Set("version", Value::Num(1));
            doc->Set("note", Value::Str("Poster spots marked in game with /keepsakes.poster.mark. Exact: the wall's point and the way it faces."));
            doc->Set("spots", Value::Arr());
        }
        auto spot = Value::Obj();
        spot.Set("hold", Value::Str(a_spot.hold));
        spot.Set("kind", Value::Str("marked"));
        if (!a_spot.world.empty()) spot.Set("world", Value::Str(a_spot.world));
        if (!a_spot.cell.empty()) spot.Set("cell", Value::Str(a_spot.cell));
        spot.Set("x", Value::Num(std::round(a_spot.x * 10) / 10));
        spot.Set("y", Value::Num(std::round(a_spot.y * 10) / 10));
        spot.Set("z", Value::Num(std::round(a_spot.z * 10) / 10));
        spot.Set("heading", Value::Num(std::round(a_spot.heading * 10) / 10));
        spot.Set("approx", Value::Boolean(false));
        auto spots = (*doc)["spots"];
        spots.Push(std::move(spot));
        doc->Set("spots", std::move(spots));
        return doc->Dump();
    }

    std::string AppendFound(std::string_view a_existing, const Spot& a_spot)
    {
        auto doc = json::Parse(a_existing);
        if (!doc || !doc->IsObject() || !(*doc)["spots"].IsArray()) {
            doc = Value::Obj();
            doc->Set("version", Value::Num(1));
            doc->Set("note", Value::Str("Inns found in game from their doors, for holds that had no inn spot (a city mod's inn). Delete a line to forget one."));
            doc->Set("spots", Value::Arr());
        }
        auto spot = Value::Obj();
        spot.Set("hold", Value::Str(a_spot.hold));
        spot.Set("kind", Value::Str(a_spot.kind));
        if (!a_spot.world.empty()) spot.Set("world", Value::Str(a_spot.world));
        if (!a_spot.cell.empty()) spot.Set("cell", Value::Str(a_spot.cell));
        if (!a_spot.door.empty()) spot.Set("door", Value::Str(a_spot.door));
        spot.Set("x", Value::Num(std::round(a_spot.x * 10) / 10));
        spot.Set("y", Value::Num(std::round(a_spot.y * 10) / 10));
        spot.Set("z", Value::Num(std::round(a_spot.z * 10) / 10));
        spot.Set("heading", Value::Num(std::round(a_spot.heading * 10) / 10));
        spot.Set("approx", Value::Boolean(a_spot.approx));
        auto spots = (*doc)["spots"];
        spots.Push(std::move(spot));
        doc->Set("spots", std::move(spots));
        return doc->Dump();
    }

    bool HasInnSpot(const std::vector<Spot>& a_spots, std::string_view a_hold)
    {
        for (const auto& s : a_spots)
            if (s.hold == a_hold && s.kind == "inn") return true;
        return false;
    }

    Show Want(bool a_postersOn, bounty::Tier a_tier, bool a_hasArt, const State& a_state, double a_now)
    {
        if (!a_postersOn || a_state.unusable) return Show::Nothing;
        if (a_tier != bounty::Tier::None) return a_hasArt && a_now >= a_state.emptyUntil ? Show::Poster : Show::Nothing;
        // the bounty is clear: a poster that was up hangs torn for a day, then goes
        if (a_state.tornSince >= 0 && a_now - a_state.tornSince < kTornDays && a_hasArt) return Show::Torn;
        return Show::Nothing;
    }

    State& Table::Get(std::uint32_t a_spot)
    {
        const auto it = std::ranges::find(_states, a_spot, &State::spot);
        if (it != _states.end()) return *it;
        _states.push_back({ a_spot });
        return _states.back();
    }

    const State* Table::Find(std::uint32_t a_spot) const
    {
        const auto it = std::ranges::find(_states, a_spot, &State::spot);
        return it == _states.end() ? nullptr : &*it;
    }

    std::vector<std::uint8_t> Table::Write() const
    {
        cosave::Writer w;
        w.U32(static_cast<std::uint32_t>(_states.size()));
        for (const auto& s : _states) {
            w.U32(s.spot);
            w.U8(static_cast<std::uint8_t>(s.shown));
            w.U32(s.placed);
            w.F64(s.tornSince);
            w.F64(s.emptyUntil);
            w.U8(static_cast<std::uint8_t>((s.refined ? 1 : 0) | (s.unusable ? 2 : 0)));
            w.F32(s.x);
            w.F32(s.y);
            w.F32(s.z);
            w.F32(s.heading);
        }
        return w.Bytes();
    }

    bool Table::Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version == 0 || a_version > kVersion) return false;
        cosave::Reader     r(a_bytes);
        std::uint32_t      count = 0;
        std::vector<State> states;
        if (!r.U32(count) || count > 10000) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            State        s;
            std::uint8_t shown, flags;
            if (!r.U32(s.spot) || !r.U8(shown) || !r.U32(s.placed) || !r.F64(s.tornSince) || !r.F64(s.emptyUntil) || !r.U8(flags) || !r.F32(s.x) ||
                !r.F32(s.y) || !r.F32(s.z) || !r.F32(s.heading))
                return false;
            s.shown = shown <= 2 ? static_cast<Show>(shown) : Show::Nothing;
            s.refined = flags & 1;
            s.unusable = false;  // tried again each load
            states.push_back(s);
        }
        _states = std::move(states);
        return true;
    }

    std::optional<std::uint32_t> Keepsakes::FreeBook(std::uint32_t a_books, const std::vector<std::uint32_t>& a_inUse) const
    {
        for (std::uint32_t b = 0; b < a_books; ++b)
            if (!ForBook(b)) return b;
        // every book has a keepsake: reuse the oldest whose book the player no longer has
        const Keepsake* oldest = nullptr;
        for (const auto& k : _items)
            if (std::ranges::find(a_inUse, k.book) == a_inUse.end() && (!oldest || k.takenDays < oldest->takenDays)) oldest = &k;
        if (!oldest) return std::nullopt;
        return oldest->book;
    }

    Keepsake& Keepsakes::Put(Keepsake a_keepsake)
    {
        std::erase_if(_items, [&](const Keepsake& k) { return k.book == a_keepsake.book; });
        _items.push_back(std::move(a_keepsake));
        return _items.back();
    }

    const Keepsake* Keepsakes::ForBook(std::uint32_t a_book) const
    {
        const auto it = std::ranges::find(_items, a_book, &Keepsake::book);
        return it == _items.end() ? nullptr : &*it;
    }

    Keepsake* Keepsakes::ForBook(std::uint32_t a_book)
    {
        const auto it = std::ranges::find(_items, a_book, &Keepsake::book);
        return it == _items.end() ? nullptr : &*it;
    }

    std::vector<std::uint32_t> Keepsakes::Hung() const
    {
        std::vector<std::uint32_t> out;
        for (const auto& k : _items)
            if (k.placed) out.push_back(k.book);
        return out;
    }

    std::vector<std::uint8_t> Keepsakes::Write() const
    {
        cosave::Writer w;
        w.U32(static_cast<std::uint32_t>(_items.size()));
        for (const auto& k : _items) {
            w.U32(k.book);
            w.Str(k.hold);
            w.U8(static_cast<std::uint8_t>(k.tier));
            w.U32(static_cast<std::uint32_t>(k.reward));
            w.F64(k.postedDays);
            w.F64(k.takenDays);
            w.Str(k.picture);
            w.U32(k.placed);
            w.Str(k.home);
        }
        return w.Bytes();
    }

    bool Keepsakes::Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version == 0 || a_version > kVersion) return false;
        cosave::Reader        r(a_bytes);
        std::uint32_t         count = 0;
        std::vector<Keepsake> items;
        if (!r.U32(count) || count > 1000) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            Keepsake      k;
            std::uint8_t  tier;
            std::uint32_t reward;
            if (!r.U32(k.book) || !r.Str(k.hold) || !r.U8(tier) || !r.U32(reward) || !r.F64(k.postedDays) || !r.F64(k.takenDays) || !r.Str(k.picture))
                return false;
            if (a_version >= 2 && (!r.U32(k.placed) || !r.Str(k.home))) return false;
            k.tier = tier <= 3 ? static_cast<bounty::Tier>(tier) : bounty::Tier::Wanted;
            k.reward = static_cast<std::int32_t>(reward);
            items.push_back(std::move(k));
        }
        _items = std::move(items);
        return true;
    }
}
