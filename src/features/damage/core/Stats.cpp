#include "Stats.h"

#include <algorithm>
#include <array>
#include <format>
#include <numeric>

namespace dovah::core
{
    namespace
    {
        // the length of the valid UTF-8 sequence that starts at text[at], or 0 if none does: no overlong forms,
        // no surrogates, nothing past U+10FFFF
        [[nodiscard]] std::size_t Utf8Length(std::string_view text, std::size_t at) noexcept
        {
            const auto lead = static_cast<unsigned char>(text[at]);
            std::size_t length = 0;
            std::uint32_t point = 0;
            if (lead < 0x80) return 1;
            if ((lead & 0xE0) == 0xC0) {
                length = 2;
                point = lead & 0x1FU;
            } else if ((lead & 0xF0) == 0xE0) {
                length = 3;
                point = lead & 0x0FU;
            } else if ((lead & 0xF8) == 0xF0) {
                length = 4;
                point = lead & 0x07U;
            } else {
                return 0;
            }
            if (at + length > text.size()) return 0;
            for (std::size_t i = 1; i < length; ++i) {
                const auto next = static_cast<unsigned char>(text[at + i]);
                if ((next & 0xC0) != 0x80) return 0;
                point = (point << 6) | (next & 0x3FU);
            }
            constexpr std::array<std::uint32_t, 5> kSmallest{ 0, 0, 0x80, 0x800, 0x10000 };
            if (point < kSmallest[length] || (point >= 0xD800 && point <= 0xDFFF) || point > 0x10FFFF) return 0;
            return length;
        }
    }

    std::string JsonEscape(std::string_view text)
    {
        std::string result;
        result.reserve(text.size());
        for (std::size_t at = 0; at < text.size(); ++at) {
            const char c = text[at];
            // DDA-38: a name from an older plugin can hold bytes that aren't UTF-8; a strict JSON reader would refuse
            // the whole reply, so each bad byte becomes U+FFFD, as the rest of DovahDamage's JSON already does
            if (static_cast<unsigned char>(c) >= 0x80) {
                const auto length = Utf8Length(text, at);
                if (length == 0) {
                    result += "\xEF\xBF\xBD";
                } else {
                    result.append(text.substr(at, length));
                    at += length - 1;
                }
                continue;
            }
            switch (c) {
            case '"': result += "\\\""; break;
            case '\\': result += "\\\\"; break;
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            case '\t': result += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    result += std::format("\\u{:04x}", static_cast<unsigned>(c));
                } else {
                    result += c;
                }
            }
        }
        return result;
    }

    ActorStats& Stats::Touch(std::uint32_t formId, const std::string& name, TimePoint when)
    {
        auto it = std::ranges::find(_actors, formId, &ActorStats::formId);
        if (it == _actors.end()) {
            if (_actors.size() < kMaxActors) {
                _actors.emplace_back();
                it = _actors.end() - 1;
            } else {
                // full, reuse whoever was seen longest ago
                it = std::ranges::min_element(_actors, {}, &ActorStats::lastSeen);
                *it = {};
            }
            it->formId = formId;
        }
        if (!name.empty()) it->name = name;
        it->lastSeen = when;
        return *it;
    }

    void Stats::Record(const StatHit& hit)
    {
        if (!(hit.amount > 0.0F)) return;
        if (hit.attacker != 0) {
            auto& attacker = Touch(hit.attacker, hit.attackerName, hit.when);
            attacker.dealt += hit.amount;
            ++attacker.hitsDealt;
            if (hit.kill) ++attacker.kills;
        }
        if (hit.target != 0) {
            auto& target = Touch(hit.target, hit.targetName, hit.when);
            target.taken += hit.amount;
            ++target.hitsTaken;
            target.killed = target.killed || hit.kill;
            target.lastHitSource = hit.sourceName;
            target.lastHitBy = hit.attackerName;
            target.lastHit = hit.when;
            target.hasLastHit = true;
        }

        if (hit.attackerIsPlayer && !hit.targetIsPlayer) {
            _totals.dealt += hit.amount;
            ++_totals.hits;
            if (hit.kill) ++_totals.kills;
            if (hit.amount > _totals.biggestHit) {
                _totals.biggestHit = hit.amount;
                _totals.biggestHitTarget = hit.targetName;
                _totals.biggestHitSource = hit.sourceName;
            }
        }
        if (hit.targetIsPlayer) {
            _totals.taken += hit.amount;
            ++_totals.hitsTaken;
        }
    }

    const ActorStats* Stats::Find(std::uint32_t formId) const noexcept
    {
        const auto it = std::ranges::find(_actors, formId, &ActorStats::formId);
        return it == _actors.end() ? nullptr : &*it;
    }

    std::string Stats::ActorsJson(std::size_t limit, TimePoint now) const
    {
        std::vector<std::size_t> order(_actors.size());
        std::iota(order.begin(), order.end(), std::size_t{ 0 });
        std::ranges::stable_sort(order, [this](std::size_t a, std::size_t b) {
            return _actors[a].dealt + _actors[a].taken > _actors[b].dealt + _actors[b].taken;
        });
        if (order.size() > limit) order.resize(limit);

        std::string json = "[";
        for (std::size_t i = 0; i < order.size(); ++i) {
            const auto& actor = _actors[order[i]];
            const double since = actor.hasLastHit ? std::chrono::duration<double>(now - actor.lastHit).count() : -1.0;
            if (i) json += ',';
            json += std::format(
                R"({{"formId":"0x{:08X}","name":"{}","dealt":{:.1f},"taken":{:.1f},"hitsDealt":{},"hitsTaken":{},"kills":{},)"
                R"("killed":{},"lastHitSource":"{}","lastHitBy":"{}","secondsSinceLastHit":{:.1f}}})",
                actor.formId, JsonEscape(actor.name), actor.dealt, actor.taken, actor.hitsDealt, actor.hitsTaken, actor.kills,
                actor.killed, JsonEscape(actor.lastHitSource), JsonEscape(actor.lastHitBy), since);
        }
        json += ']';
        return json;
    }

    void Stats::Clear() noexcept
    {
        _actors.clear();
        _totals = {};
    }
}
