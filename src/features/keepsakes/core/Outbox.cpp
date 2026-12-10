#include "core/Outbox.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

#include "core/CoSave.h"

namespace keepsakes::mail
{
    namespace
    {
        // which holds share a border (the bounty watcher's keys)
        constexpr std::array<std::pair<std::string_view, std::string_view>, 16> kBorders{ {
            { "Haafingar", "Hjaalmarch" }, { "Haafingar", "Reach" },
            { "Reach", "Hjaalmarch" }, { "Reach", "Whiterun" }, { "Reach", "Falkreath" },
            { "Hjaalmarch", "Whiterun" }, { "Hjaalmarch", "Pale" },
            { "Whiterun", "Falkreath" }, { "Whiterun", "Pale" }, { "Whiterun", "Eastmarch" }, { "Whiterun", "Rift" },
            { "Falkreath", "Rift" },
            { "Pale", "Winterhold" }, { "Pale", "Eastmarch" },
            { "Winterhold", "Eastmarch" },
            { "Eastmarch", "Rift" },
        } };

        std::string_view Trim(std::string_view a_text)
        {
            while (!a_text.empty() && static_cast<unsigned char>(a_text.front()) <= ' ') a_text.remove_prefix(1);
            while (!a_text.empty() && static_cast<unsigned char>(a_text.back()) <= ' ') a_text.remove_suffix(1);
            return a_text;
        }

        // at most a_max characters, cut on a whole UTF-8 character
        std::string Cut(std::string_view a_text, std::size_t a_max)
        {
            std::size_t bytes = 0, chars = 0;
            while (bytes < a_text.size() && chars < a_max) {
                const auto lead = static_cast<unsigned char>(a_text[bytes]);
                const std::size_t len = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2 : (lead >> 4) == 0xE ? 3 : (lead >> 3) == 0x1E ? 4 : 1;
                if (bytes + len > a_text.size()) break;
                bytes += len;
                ++chars;
            }
            return std::string(a_text.substr(0, bytes));
        }
    }

    std::string_view PurposeKey(Purpose a_purpose)
    {
        switch (a_purpose) {
        case Purpose::KeepInTouch: return "Keep in touch";
        case Purpose::Thank: return "Thank them";
        case Purpose::Apologise: return "Apologise";
        case Purpose::Gift: return "Send a gift of gold";
        case Purpose::Invite: return "Invite them to your home";
        }
        return "Keep in touch";
    }

    std::string_view PurposeName(Purpose a_purpose)
    {
        switch (a_purpose) {
        case Purpose::KeepInTouch: return "keep-in-touch";
        case Purpose::Thank: return "thank";
        case Purpose::Apologise: return "apologise";
        case Purpose::Gift: return "gift";
        case Purpose::Invite: return "invite";
        }
        return "keep-in-touch";
    }

    std::optional<Purpose> PurposeOf(std::string_view a_name)
    {
        for (const auto p : kPurposes)
            if (PurposeName(p) == a_name) return p;
        return std::nullopt;
    }

    double DeliveryDays(std::string_view a_fromHold, std::string_view a_toHold)
    {
        if (a_fromHold.empty() || a_toHold.empty()) return 2.0;
        if (a_fromHold == a_toHold) return 1.0;
        for (const auto& [a, b] : kBorders)
            if ((a == a_fromHold && b == a_toHold) || (a == a_toHold && b == a_fromHold)) return 2.0;
        return 3.0;
    }

    std::int32_t Postage(double a_days) { return 5 * static_cast<std::int32_t>(std::ceil(a_days)); }

    std::optional<std::int32_t> RankAfter(Purpose a_purpose, std::int32_t a_rank, std::int32_t a_gold)
    {
        switch (a_purpose) {
        case Purpose::Apologise:
            // an apology mends a grudge (rival or enemy back to acquaintance); it makes no friends
            if (a_rank < 0) return 0;
            return std::nullopt;
        case Purpose::Gift:
            if (a_gold < 50) return std::nullopt;  // a token gift is thanked, not loved
            [[fallthrough]];
        case Purpose::KeepInTouch:
        case Purpose::Thank:
            // an acquaintance becomes a friend; a friend stays a friend
            if (a_rank == 0) return 1;
            return std::nullopt;
        case Purpose::Invite:
            return std::nullopt;  // the visit does it, if they come and the player is home
        }
        return std::nullopt;
    }

    bool Accepts(std::int32_t a_rank) { return a_rank >= 0; }

    bool IsHome(const Outgoing& a_letter, std::string_view a_cell)
    {
        if (a_cell.empty()) return false;
        std::string_view cells = a_letter.home;
        while (!cells.empty()) {
            const auto semi = cells.find(';');
            if (cells.substr(0, semi) == a_cell) return true;
            cells = semi == std::string_view::npos ? std::string_view{} : cells.substr(semi + 1);
        }
        return false;
    }

    std::optional<std::size_t> HomeByDoor(const std::vector<Door>& a_doors, const std::vector<std::string>& a_homes)
    {
        std::optional<std::size_t> best;
        float                      nearest = kHomeDoorReach;
        for (const auto& door : a_doors) {
            if (!(door.distance <= nearest)) continue;
            for (std::size_t i = 0; i < a_homes.size(); ++i) {
                Outgoing probe;
                probe.home = a_homes[i];
                if (IsHome(probe, door.into)) {
                    best = i;
                    nearest = door.distance;
                    break;
                }
            }
        }
        return best;
    }

    VisitStep NextVisitStep(const Outgoing& a_letter, double a_now, bool a_playerHome)
    {
        switch (a_letter.visit) {
        case Outgoing::Visit::Accepted:
            if (a_now >= a_letter.visitDay + kVisitWindow) return VisitStep::Miss;
            if (a_now >= a_letter.visitDay && a_playerHome) return VisitStep::Arrive;
            return VisitStep::Wait;
        case Outgoing::Visit::Arrived:
            if (!a_playerHome || a_now >= a_letter.arrived + kVisitLength) return VisitStep::Leave;
            return VisitStep::Wait;
        default:
            return VisitStep::Wait;
        }
    }

    std::string CleanText(std::string_view a_text) { return Cut(Trim(a_text), kMaxText); }

    std::string FirstWords(std::string_view a_text)
    {
        auto text = Trim(a_text);
        for (std::size_t i = 0; i < text.size(); ++i)
            if (text[i] == '.' || text[i] == '!' || text[i] == '?' || text[i] == '\n') {
                text = text.substr(0, text[i] == '\n' ? i : i + 1);
                break;
            }
        auto out = Cut(Trim(text), 80);
        if (out.size() < Trim(text).size()) out += "...";
        return out;
    }

    std::string_view CannotSend(const WriteCheck& a_check, std::int32_t a_cost)
    {
        if ((!a_check.desk && (!a_check.quill || !a_check.inkwell)) || a_check.paper < 1)
            return "You need a roll of paper, and a desk with an inkwell or a quill and an inkwell of your own.";
        if (a_check.onTheirWay >= kMaxOnTheirWay) return "Too many of your letters are still on the road.";
        if (a_check.gold < a_cost) return "You don't have enough gold for that.";
        return {};
    }

    std::uint32_t Outbox::Send(Outgoing a_letter, double a_now, double a_days)
    {
        a_letter.id = _nextId++;
        a_letter.written = a_now;
        a_letter.arrives = a_now + a_days;
        a_letter.state = Outgoing::State::OnItsWay;
        a_letter.settled = -1;
        _letters.push_back(std::move(a_letter));
        return _letters.back().id;
    }

    std::uint32_t Outbox::Seal(Outgoing a_letter, double a_now, double a_days, std::uint32_t a_book)
    {
        a_letter.id = _nextId++;
        a_letter.written = a_now;
        a_letter.days = a_days;
        a_letter.arrives = -1;
        a_letter.posted = -1;
        a_letter.book = a_book;
        a_letter.state = Outgoing::State::Sealed;
        a_letter.settled = -1;
        _letters.push_back(std::move(a_letter));
        return _letters.back().id;
    }

    bool Outbox::Post(std::uint32_t a_id, double a_now)
    {
        auto* l = Find(a_id);
        if (!l || l->state != Outgoing::State::Sealed) return false;
        l->state = Outgoing::State::OnItsWay;
        l->posted = a_now;
        l->arrives = a_now + l->days;
        l->book = Outgoing::kNoBook;
        return true;
    }

    std::optional<Outgoing> Outbox::Tear(std::uint32_t a_id, bool a_bookAway)
    {
        const auto it = std::ranges::find_if(_letters, [&](const Outgoing& l) { return l.id == a_id && l.state == Outgoing::State::Sealed; });
        if (it == _letters.end()) return std::nullopt;
        auto torn = std::move(*it);
        _letters.erase(it);
        if (a_bookAway) _retired.insert(torn.book);
        return torn;
    }

    std::vector<Outgoing*> Outbox::Sealed()
    {
        std::vector<Outgoing*> out;
        for (auto& l : _letters)
            if (l.state == Outgoing::State::Sealed) out.push_back(&l);
        return out;
    }

    Outgoing* Outbox::ForBook(std::uint32_t a_book)
    {
        const auto it = std::ranges::find_if(_letters, [&](const Outgoing& l) { return l.state == Outgoing::State::Sealed && l.book == a_book; });
        return it == _letters.end() ? nullptr : &*it;
    }

    std::optional<std::uint32_t> Outbox::FreeBook() const
    {
        const auto free = [&](std::uint32_t b) {
            return std::ranges::none_of(_letters, [&](const Outgoing& l) { return l.state == Outgoing::State::Sealed && l.book == b; });
        };
        // a retired book only when every other one is in use (DKS-27)
        for (const bool retired : { false, true })
            for (std::uint32_t b = 0; b < kSealedBooks; ++b)
                if (free(b) && _retired.contains(b) == retired) return b;
        return std::nullopt;
    }

    std::vector<Outgoing*> Outbox::Visits()
    {
        std::vector<Outgoing*> out;
        for (auto& l : _letters)
            if (l.visit == Outgoing::Visit::Accepted || l.visit == Outgoing::Visit::Arrived) out.push_back(&l);
        return out;
    }

    std::vector<Outgoing*> Outbox::Due(double a_now)
    {
        std::vector<Outgoing*> due;
        for (auto& l : _letters)
            if (l.state == Outgoing::State::OnItsWay && l.arrives <= a_now) due.push_back(&l);
        return due;
    }

    void Outbox::Settle(std::uint32_t a_id, Outgoing::State a_state, double a_now)
    {
        if (auto* l = Find(a_id); l && l->state == Outgoing::State::OnItsWay) {
            l->state = a_state;
            l->settled = a_now;
        }
    }

    std::size_t Outbox::OnTheirWay() const
    {
        return static_cast<std::size_t>(std::ranges::count_if(_letters, [](const Outgoing& l) {
            return l.state == Outgoing::State::OnItsWay || l.state == Outgoing::State::Sealed;
        }));
    }

    Outgoing* Outbox::Find(std::uint32_t a_id)
    {
        const auto it = std::ranges::find(_letters, a_id, &Outgoing::id);
        return it == _letters.end() ? nullptr : &*it;
    }

    void Outbox::Clear()
    {
        _letters.clear();
        _nextId = 1;
        _retired.clear();
    }

    std::vector<std::uint8_t> Outbox::Write() const
    {
        cosave::Writer w;
        w.U32(_nextId);
        w.U32(static_cast<std::uint32_t>(_letters.size()));
        for (const auto& l : _letters) {
            w.U32(l.id);
            w.U8(static_cast<std::uint8_t>(l.purpose));
            w.Str(l.to);
            w.Str(l.toName);
            w.Str(l.toHold);
            w.Str(l.text);
            w.U32(static_cast<std::uint32_t>(l.gold));
            w.F64(l.written);
            w.F64(l.arrives);
            w.F64(l.settled);
            w.U8(static_cast<std::uint8_t>(l.state));
            w.F64(l.days);
            w.F64(l.posted);
            w.U32(l.book);
            w.Str(l.home);
            w.Str(l.homeName);
            w.F64(l.visitDay);
            w.F64(l.arrived);
            w.U8(static_cast<std::uint8_t>(l.visit));
        }
        w.U32(static_cast<std::uint32_t>(_retired.size()));
        for (const auto b : _retired) w.U32(b);
        return w.Bytes();
    }

    bool Outbox::Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version == 0 || a_version > kVersion) return false;
        cosave::Reader        r(a_bytes);
        std::uint32_t         nextId = 1, count = 0;
        std::vector<Outgoing> letters;
        if (!r.U32(nextId) || !r.U32(count) || count > 100000) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            Outgoing      l;
            std::uint8_t  purpose, state;
            std::uint32_t gold;
            if (!r.U32(l.id) || !r.U8(purpose) || !r.Str(l.to) || !r.Str(l.toName) || !r.Str(l.toHold) || !r.Str(l.text) || !r.U32(gold) ||
                !r.F64(l.written) || !r.F64(l.arrives) || !r.F64(l.settled) || !r.U8(state))
                return false;
            std::uint8_t visit = 0;
            if (a_version >= 2 && (!r.F64(l.days) || !r.F64(l.posted) || !r.U32(l.book) || !r.Str(l.home) || !r.Str(l.homeName) || !r.F64(l.visitDay) ||
                                      !r.F64(l.arrived) || !r.U8(visit)))
                return false;
            if (purpose < 1 || purpose > static_cast<std::uint8_t>(Purpose::Invite) || state > static_cast<std::uint8_t>(Outgoing::State::Sealed) ||
                visit > static_cast<std::uint8_t>(Outgoing::Visit::Missed))
                return false;
            l.visit = static_cast<Outgoing::Visit>(visit);
            l.purpose = static_cast<Purpose>(purpose);
            l.state = static_cast<Outgoing::State>(state);
            l.gold = static_cast<std::int32_t>(gold);
            nextId = std::max(nextId, l.id + 1);
            letters.push_back(std::move(l));
        }
        std::set<std::uint32_t> retired;
        if (a_version >= 3) {
            std::uint32_t n = 0;
            if (!r.U32(n) || n > kSealedBooks) return false;
            for (std::uint32_t i = 0; i < n; ++i) {
                std::uint32_t b = 0;
                if (!r.U32(b) || b >= kSealedBooks) return false;
                retired.insert(b);
            }
        }
        _retired = std::move(retired);
        _letters = std::move(letters);
        _nextId = nextId;
        return true;
    }
}
