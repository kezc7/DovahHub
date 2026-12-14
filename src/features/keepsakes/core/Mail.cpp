#include "core/Mail.h"

#include <algorithm>

#include "core/CoSave.h"

namespace keepsakes::mail
{
    int Priority(Trigger a_trigger)
    {
        switch (a_trigger) {
        case Trigger::KilledKin: return 90;
        case Trigger::Married: return 85;
        case Trigger::FollowerDied: return 80;
        case Trigger::Adopted: return 75;
        case Trigger::Thane: return 70;
        case Trigger::BoughtHome: return 60;
        case Trigger::Posters: return 55;
        case Trigger::Milestone: return 50;
        case Trigger::LongAway: return 40;
        case Trigger::FriendRankRose: return 30;
        case Trigger::Warranty: return 10;  // a joke: it waits behind everything
        case Trigger::Nazeem: return 10;    // so does Nazeem
        case Trigger::Belethor: return 10;  // and an advert
        case Trigger::ReplyKeepInTouch:
        case Trigger::ReplyThank:
        case Trigger::ReplyApology:
        case Trigger::ReplyGift:
        case Trigger::ReplyInvite:
        case Trigger::ReplyInviteDeclined:
        case Trigger::MissedVisit:
        case Trigger::Returned: return 65;  // answers: outside the limits anyway
        }
        return 0;
    }

    bool IsAnswer(Trigger a_trigger)
    {
        return a_trigger == Trigger::ReplyKeepInTouch || a_trigger == Trigger::ReplyThank || a_trigger == Trigger::ReplyApology ||
               a_trigger == Trigger::ReplyGift || a_trigger == Trigger::Returned || a_trigger == Trigger::ReplyInvite ||
               a_trigger == Trigger::ReplyInviteDeclined || a_trigger == Trigger::MissedVisit;
    }

    bool IsPrompt(Trigger a_trigger)
    {
        return a_trigger == Trigger::Married || a_trigger == Trigger::Adopted || a_trigger == Trigger::BoughtHome || a_trigger == Trigger::Thane;
    }

    namespace
    {
        // outside the limits: answers to the player's letters and news of what they just did (DKS-33)
        bool Unlimited(Trigger a_trigger) { return IsAnswer(a_trigger) || IsPrompt(a_trigger); }

        // the order letters go in, and the order they're kept when the queue is crowded: those outside the limits
        // first, then by importance
        int Rank(Trigger a_trigger) { return (Unlimited(a_trigger) ? 1000 : 0) + Priority(a_trigger); }

        bool Before(const Letter& a, const Letter& b) { return Rank(a.trigger) != Rank(b.trigger) ? Rank(a.trigger) > Rank(b.trigger) : a.queued < b.queued; }

        // DHUB-246: a letter with gold in it (the player's own, sent back when a letter couldn't be delivered) waits
        // until a book is free: it never goes stale, and never gives way in a crowded queue
        bool Kept(const Letter& a_letter) { return a_letter.gold > 0; }

        std::string Lower(std::string_view a_text)
        {
            std::string out(a_text);
            for (auto& c : out)
                if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            return out;
        }

        bool Ascii(std::string_view a_text)
        {
            return std::ranges::all_of(a_text, [](char c) { return static_cast<unsigned char>(c) < 0x80; });
        }

        bool WordChar(char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '\'' || static_cast<unsigned char>(c) >= 0x80; }

        // a_word in a_text: as a whole word, ignoring case, for ASCII; as written, for anything else (no spaces in CJK)
        bool Names(const std::string& a_lowerText, std::string_view a_text, std::string_view a_word)
        {
            if (a_word.size() < 3) return false;
            if (!Ascii(a_word)) return a_text.find(a_word) != std::string_view::npos;
            const auto word = Lower(a_word);
            for (auto at = a_lowerText.find(word); at != std::string::npos; at = a_lowerText.find(word, at + 1)) {
                const bool before = at == 0 || !WordChar(a_lowerText[at - 1]);
                const bool after = at + word.size() >= a_lowerText.size() || !WordChar(a_lowerText[at + word.size()]);
                if (before && after) return true;
            }
            return false;
        }

        std::string_view TrimText(std::string_view a_text)
        {
            while (!a_text.empty() && static_cast<unsigned char>(a_text.front()) <= ' ') a_text.remove_prefix(1);
            while (!a_text.empty() && static_cast<unsigned char>(a_text.back()) <= ' ') a_text.remove_suffix(1);
            return a_text;
        }
    }

    About ReadAbout(std::string_view a_text, const std::vector<std::string>& a_people, const std::vector<std::string>& a_places,
        std::string_view a_writer)
    {
        // a question: the sentence that ends with the first "?"
        if (const auto q = a_text.find('?'); q != std::string_view::npos) {
            std::size_t start = 0;
            for (std::size_t i = q; i-- > 0;)
                if (a_text[i] == '.' || a_text[i] == '!' || a_text[i] == '?' || a_text[i] == '\n') {
                    start = i + 1;
                    break;
                }
            const auto question = TrimText(a_text.substr(start, q + 1 - start));
            if (question.size() > 1 && question.size() <= 80) return { Topic::Question, std::string(question) };
        }
        const auto lower = Lower(a_text);
        for (const auto& person : a_people)
            if (person != a_writer && Names(lower, a_text, person)) return { Topic::Person, person };
        for (const auto& place : a_places) {
            std::string_view short_ = place;
            if (short_.starts_with("The ") || short_.starts_with("the ")) short_.remove_prefix(4);
            if (short_.ends_with(" Hold")) short_.remove_suffix(5);
            if (Names(lower, a_text, place)) return { Topic::Place, place };
            if (short_ != place && Names(lower, a_text, short_)) return { Topic::Place, std::string(short_) };
        }
        return {};
    }

    std::string_view Name(Trigger a_trigger)
    {
        switch (a_trigger) {
        case Trigger::Married: return "married";
        case Trigger::Adopted: return "adopted";
        case Trigger::BoughtHome: return "home";
        case Trigger::Thane: return "thane";
        case Trigger::KilledKin: return "killed kin";
        case Trigger::FollowerDied: return "follower died";
        case Trigger::LongAway: return "long away";
        case Trigger::FriendRankRose: return "friend";
        case Trigger::Milestone: return "milestone";
        case Trigger::Posters: return "posters";
        case Trigger::Warranty: return "warranty";
        case Trigger::Nazeem: return "nazeem";
        case Trigger::Belethor: return "belethor";
        case Trigger::ReplyKeepInTouch: return "reply (keeping in touch)";
        case Trigger::ReplyThank: return "reply (thanks)";
        case Trigger::ReplyApology: return "reply (apology)";
        case Trigger::ReplyGift: return "reply (gift)";
        case Trigger::Returned: return "returned";
        case Trigger::ReplyInvite: return "reply (invitation accepted)";
        case Trigger::ReplyInviteDeclined: return "reply (invitation declined)";
        case Trigger::MissedVisit: return "missed visit";
        }
        return "?";
    }

    Letter* Mail::Queue(Letter a_letter, double a_now)
    {
        dropped.clear();
        if (!a_letter.key.empty() && std::ranges::any_of(_letters, [&](const Letter& l) { return l.key == a_letter.key; })) return nullptr;
        a_letter.id = _nextId++;
        a_letter.queued = a_now;
        _letters.push_back(std::move(a_letter));
        const auto id = _letters.back().id;
        // too many waiting: the least important (then the oldest) waiting gives way
        while (Waiting() > kMaxWaiting) {
            auto worst = _letters.end();
            for (auto it = _letters.begin(); it != _letters.end(); ++it) {
                if (it->sent >= 0 || Kept(*it)) continue;
                if (worst == _letters.end() || Rank(it->trigger) < Rank(worst->trigger) ||
                    (Rank(it->trigger) == Rank(worst->trigger) && it->queued < worst->queued))
                    worst = it;
            }
            if (worst == _letters.end()) break;  // every one waiting carries gold
            dropped.push_back(*worst);
            _letters.erase(worst);
        }
        return Find(id);
    }

    std::optional<HorseSale> HorseSaleOf(std::string_view a_source, std::string_view a_kind, std::string_view a_key)
    {
        if (a_source != "stable" || (a_kind != "acquired" && a_kind != "joined") || !a_key.starts_with("horse:")) return std::nullopt;
        constexpr std::string_view kBought = ":bought";
        const auto                 at = a_key.find(kBought);
        if (at == std::string_view::npos || at <= 6) return std::nullopt;
        HorseSale sale{ std::string(a_key.substr(6, at - 6)), {} };
        auto      rest = a_key.substr(at + kBought.size());
        if (rest.starts_with(":")) rest.remove_prefix(1);
        else if (!rest.empty()) return std::nullopt;  // ":boughtX" isn't a sale
        // the seller is a FormKey: "Plugin|0xID"
        if (const auto bar = rest.find('|'); bar != std::string_view::npos && bar > 0 && bar + 1 < rest.size()) sale.seller = std::string(rest);
        return sale;
    }

    std::string WarrantyKey(const HorseSale& a_sale, bool a_everyHorse) { return a_everyHorse ? "warranty:" + a_sale.horse : "warranty"; }

    std::uint32_t Mail::SentSince(double a_since) const
    {
        // answers to the player's own letters, and news of what they just did, don't use up the day's or the week's news
        return static_cast<std::uint32_t>(std::ranges::count_if(_letters, [&](const Letter& l) { return l.sent >= 0 && l.sent > a_since && !Unlimited(l.trigger); }));
    }

    Whereabouts Where(const Letter& a_letter, const std::vector<std::uint32_t>& a_booksInPack)
    {
        if (a_letter.read >= 0) return Whereabouts::Read;
        if (a_letter.sent < 0) return Whereabouts::Waiting;
        // the inventory is the truth: a book the player carries has arrived, however it came
        if (a_letter.book != Letter::kNoBook && std::ranges::find(a_booksInPack, a_letter.book) != a_booksInPack.end()) return Whereabouts::InPack;
        return Whereabouts::Away;
    }

    std::vector<Mail::Arrival> Mail::Arrivals(double a_now, const Limits& a_limits) const
    {
        // Next, played forward an hour at a time: one letter a step, as the timer would send it
        constexpr double kStep = 1.0 / 24.0;
        std::vector<double>        sent;  // the sends that count against the limits, real and played forward
        std::vector<const Letter*> waiting;
        for (const auto& l : _letters) {
            if (l.sent >= 0) {
                if (!Unlimited(l.trigger)) sent.push_back(l.sent);
            } else {
                waiting.push_back(&l);
            }
        }
        std::ranges::stable_sort(waiting, [](const Letter* a, const Letter* b) { return Before(*a, *b); });
        const auto since = [&](double a_from) { return std::ranges::count_if(sent, [&](double d) { return d > a_from; }); };
        std::vector<Arrival> out;
        for (int step = 0; !waiting.empty() && step <= static_cast<int>((kStaleDays + 7.0) / kStep); ++step) {
            const double t = a_now + step * kStep;
            std::erase_if(waiting, [&](const Letter* l) { return !Kept(*l) && t - l->queued > kStaleDays; });  // gone stale first
            const bool limited = since(t - 1.0) >= a_limits.perDay || since(t - 7.0) >= a_limits.perWeek;
            const auto next = std::ranges::find_if(waiting, [&](const Letter* l) { return l->after <= t && (!limited || Unlimited(l->trigger)); });
            if (next == waiting.end()) continue;
            out.push_back({ (*next)->id, t - a_now });
            if (!Unlimited((*next)->trigger)) sent.push_back(t);
            waiting.erase(next);
        }
        return out;
    }

    Letter* Mail::Next(double a_now, const Limits& a_limits)
    {
        dropped.clear();
        // stale news goes
        std::erase_if(_letters, [&](const Letter& l) {
            const bool stale = l.sent < 0 && !Kept(l) && a_now - l.queued > kStaleDays;
            if (stale) dropped.push_back(l);
            return stale;
        });
        const bool limited = SentSince(a_now - 1.0) >= a_limits.perDay || SentSince(a_now - 7.0) >= a_limits.perWeek;
        Letter*    best = nullptr;
        for (auto& l : _letters) {
            if (l.sent >= 0 || l.after > a_now) continue;
            if (limited && !Unlimited(l.trigger)) continue;  // an answer, or news of what the player did, comes whatever the limits
            if (!best || Before(l, *best)) best = &l;
        }
        return best;
    }

    void Mail::MarkSent(std::uint32_t a_id, std::uint32_t a_book, double a_now)
    {
        if (auto* l = Find(a_id)) {
            l->sent = a_now;
            l->book = a_book;
        }
    }

    std::string_view ThaneHold(std::uint16_t a_stage)
    {
        static constexpr std::string_view kHolds[] = { "Reach", "Rift", "Haafingar", "Whiterun", "Eastmarch", "Hjaalmarch", "Pale", "Winterhold", "Falkreath" };
        if (a_stage % 10 != 5 || a_stage < 15 || a_stage > 95) return {};
        return kHolds[a_stage / 10 - 1];
    }

    bool Mail::Drop(std::uint32_t a_id)
    {
        return std::erase_if(_letters, [&](const Letter& l) { return l.id == a_id && l.sent < 0; }) > 0;
    }

    Letter* Mail::MarkRead(std::uint32_t a_id, double a_now)
    {
        auto* l = Find(a_id);
        if (!l || l->read >= 0) return nullptr;
        l->read = a_now;
        return l;
    }

    std::optional<std::uint32_t> Mail::FreeBook(std::uint32_t a_books, const std::vector<std::uint32_t>& a_inPack) const
    {
        const auto inUse = [&](std::uint32_t b) { return std::ranges::any_of(_letters, [&](const Letter& l) { return l.book == b; }); };
        for (std::uint32_t b = 0; b < a_books; ++b)
            if (!inUse(b)) return b;
        // a book whose newest letter was read, and that the player no longer carries (sold, dropped, stored)
        const auto newest = [&](std::uint32_t b) {
            const Letter* n = nullptr;
            for (const auto& l : _letters)
                if (l.book == b && (!n || l.sent > n->sent)) n = &l;
            return n;
        };
        const Letter* oldest = nullptr;
        for (std::uint32_t b = 0; b < a_books; ++b) {
            const auto* n = newest(b);
            if (!n || n->read < 0) continue;  // a sealed letter is never taken back
            if (std::ranges::find(a_inPack, b) == a_inPack.end()) return b;
            if (!oldest || n->read < oldest->read) oldest = n;
        }
        if (oldest) return oldest->book;
        return std::nullopt;
    }

    Letter* Mail::Find(std::uint32_t a_id)
    {
        const auto it = std::ranges::find(_letters, a_id, &Letter::id);
        return it == _letters.end() ? nullptr : &*it;
    }

    Letter* Mail::ForBook(std::uint32_t a_book)
    {
        Letter* n = nullptr;
        for (auto& l : _letters)
            if (l.book == a_book && l.sent >= 0 && (!n || l.sent > n->sent)) n = &l;
        return n;
    }

    std::size_t Mail::Waiting() const
    {
        return static_cast<std::size_t>(std::ranges::count_if(_letters, [](const Letter& l) { return l.sent < 0; }));
    }

    void Mail::Clear()
    {
        _letters.clear();
        _nextId = 1;
        dropped.clear();
    }

    std::vector<std::uint8_t> Mail::Write() const
    {
        cosave::Writer w;
        w.U32(_nextId);
        w.U32(static_cast<std::uint32_t>(_letters.size()));
        for (const auto& l : _letters) {
            w.U32(l.id);
            w.U8(static_cast<std::uint8_t>(l.trigger));
            w.U8(static_cast<std::uint8_t>(l.voice));
            w.U32(l.variant);
            w.Str(l.from);
            w.Str(l.fromName);
            w.Str(l.subject);
            w.Str(l.place);
            w.Str(l.extra);
            w.Str(l.key);
            w.U32(static_cast<std::uint32_t>(l.gold));
            w.F64(l.queued);
            w.F64(l.sent);
            w.F64(l.read);
            w.U32(l.book);
            w.F64(l.after);
            w.U8(static_cast<std::uint8_t>(l.about.topic));
            w.Str(l.about.what);
            w.U8(l.care);
        }
        return w.Bytes();
    }

    bool Mail::Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version == 0 || a_version > kVersion) return false;
        cosave::Reader      r(a_bytes);
        std::uint32_t       nextId = 1, count = 0;
        std::vector<Letter> letters;
        if (!r.U32(nextId) || !r.U32(count) || count > 100000) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            Letter        l;
            std::uint8_t  trigger, voice;
            std::uint32_t gold;
            if (!r.U32(l.id) || !r.U8(trigger) || !r.U8(voice) || !r.U32(l.variant) || !r.Str(l.from) || !r.Str(l.fromName) || !r.Str(l.subject) ||
                !r.Str(l.place) || !r.Str(l.extra) || !r.Str(l.key) || !r.U32(gold) || !r.F64(l.queued) || !r.F64(l.sent) || !r.F64(l.read) || !r.U32(l.book))
                return false;
            if (a_version >= 2 && !r.F64(l.after)) return false;
            if (a_version >= 3) {
                std::uint8_t topic = 0;
                if (!r.U8(topic) || !r.Str(l.about.what) || topic > static_cast<std::uint8_t>(Topic::Place)) return false;
                l.about.topic = static_cast<Topic>(topic);
            }
            if (a_version >= 4 && (!r.U8(l.care) || l.care > 8)) return false;
            if (trigger < 1 || trigger > static_cast<std::uint8_t>(Trigger::MissedVisit) || voice > static_cast<std::uint8_t>(Voice::Merchant)) return false;
            l.trigger = static_cast<Trigger>(trigger);
            l.voice = static_cast<Voice>(voice);
            l.gold = static_cast<std::int32_t>(gold);
            nextId = std::max(nextId, l.id + 1);
            letters.push_back(std::move(l));
        }
        _letters = std::move(letters);
        _nextId = nextId;
        return true;
    }
}
