#include "core/SelfTest.h"

#include "third_party/nlohmann/json.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>

namespace dovah::core::selftest
{
    namespace
    {
        [[nodiscard]] std::vector<std::string_view> Split(std::string_view text, char separator)
        {
            std::vector<std::string_view> parts;
            std::size_t start = 0;
            while (true) {
                const auto at = text.find(separator, start);
                parts.push_back(text.substr(start, at == std::string_view::npos ? std::string_view::npos : at - start));
                if (at == std::string_view::npos) break;
                start = at + 1;
            }
            return parts;
        }

        [[nodiscard]] std::optional<double> Number(std::string_view text)
        {
            double value{};
            const auto* end = text.data() + text.size();
            const auto [ptr, error] = std::from_chars(text.data(), end, value);
            if (error != std::errc{} || ptr != end || !std::isfinite(value)) return std::nullopt;
            return value;
        }

        [[nodiscard]] std::optional<Glyph> ParseGlyph(std::string_view text)
        {
            const auto fields = Split(text, ',');
            if (fields.size() != 5) return std::nullopt;
            const auto width = Number(fields[0]);
            if (!width) return std::nullopt;
            Glyph glyph{ *width, std::nullopt };
            if (fields[1] == "-") return glyph;
            std::array<double, 4> box{};
            for (std::size_t i = 0; i < 4; ++i) {
                const auto value = Number(fields[i + 1]);
                if (!value) return std::nullopt;
                box[i] = *value;
            }
            glyph.box = box;
            return glyph;
        }

        [[nodiscard]] bool Near(double a, double b) noexcept { return std::abs(a - b) < 0.01; }

        [[nodiscard]] bool Same(const Glyph& a, const Glyph& b) noexcept
        {
            if (!Near(a.width, b.width)) return false;
            if (a.box.has_value() != b.box.has_value()) return false;
            if (!a.box) return true;
            for (std::size_t i = 0; i < 4; ++i) {
                if (!Near((*a.box)[i], (*b.box)[i])) return false;
            }
            return true;
        }

        [[nodiscard]] std::string Plural(std::uint32_t count, std::string_view one, std::string_view many)
        {
            return std::format("{} {}", count, count == 1 ? one : many);
        }

        void AppendUtf8(std::string& out, char32_t c)
        {
            if (c < 0x80) {
                out += static_cast<char>(c);
            } else if (c < 0x800) {
                out += static_cast<char>(0xC0 | (c >> 6));
                out += static_cast<char>(0x80 | (c & 0x3F));
            } else if (c < 0x10000) {
                out += static_cast<char>(0xE0 | (c >> 12));
                out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (c & 0x3F));
            } else {
                out += static_cast<char>(0xF0 | (c >> 18));
                out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
                out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (c & 0x3F));
            }
        }

        [[nodiscard]] std::u32string Decode(std::string_view text)
        {
            std::u32string out;
            for (std::size_t i = 0; i < text.size();) {
                const auto lead = static_cast<unsigned char>(text[i]);
                const std::size_t length = lead < 0x80 ? 1 : (lead >> 5) == 0x6 ? 2 : (lead >> 4) == 0xE ? 3 : (lead >> 3) == 0x1E ? 4 : 0;
                if (length == 0 || i + length > text.size()) {
                    ++i;
                    continue;
                }
                char32_t c = length == 1 ? lead : lead & (0x7F >> length);
                for (std::size_t k = 1; k < length; ++k) c = (c << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
                out += c;
                i += length;
            }
            return out;
        }

        // the characters, quoted, for a detail: "ą, ę" (at most eight)
        [[nodiscard]] std::string Listed(std::u32string_view characters, const std::vector<std::size_t>& which)
        {
            std::string out;
            for (std::size_t n = 0; n < which.size() && n < 8; ++n) {
                if (n) out += ", ";
                AppendUtf8(out, characters[which[n]]);
            }
            if (which.size() > 8) out += std::format(" and {} more", which.size() - 8);
            return out;
        }
    }

    std::string_view ResultWord(Result result) noexcept
    {
        switch (result) {
        case Result::Pass: return "PASS";
        case Result::Fail: return "FAIL";
        default: return "SKIP";
        }
    }

    std::string_view ResultJsonWord(Result result) noexcept
    {
        switch (result) {
        case Result::Pass: return "pass";
        case Result::Fail: return "fail";
        default: return "skip";
        }
    }

    bool ValidStepId(std::string_view step) noexcept
    {
        if (step.empty() || step.size() > 48) return false;
        return std::all_of(step.begin(), step.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        });
    }

    std::string CleanDetail(std::string_view detail)
    {
        std::string flat;
        bool space = false;
        for (const char c : detail) {
            if (c == '\r' || c == '\n' || c == '\t' || c == ' ') {
                space = !flat.empty();
                continue;
            }
            if (space) flat += ' ';
            space = false;
            flat += c;
        }
        // cut at a whole character
        std::size_t characters = 0;
        for (std::size_t i = 0; i < flat.size(); ++i) {
            if ((static_cast<unsigned char>(flat[i]) & 0xC0) == 0x80) continue;
            if (++characters > kDetailLimit) return flat.substr(0, i);
        }
        return flat;
    }

    std::string Report::Add(std::string_view step, Result result, std::string_view detail)
    {
        if (Has(step)) return {};
        _steps.push_back({ std::string(step), result, CleanDetail(detail) });
        return Line(_steps.back());
    }

    bool Report::Has(std::string_view step) const noexcept
    {
        return std::any_of(_steps.begin(), _steps.end(), [step](const Step& s) { return s.step == step; });
    }

    std::vector<std::string_view> Report::Missing() const
    {
        std::vector<std::string_view> missing;
        for (const auto step : kSteps) {
            if (!Has(step)) missing.push_back(step);
        }
        return missing;
    }

    std::uint32_t Report::Count(Result result) const noexcept
    {
        return static_cast<std::uint32_t>(std::count_if(_steps.begin(), _steps.end(), [result](const Step& s) { return s.result == result; }));
    }

    std::string Report::DoneLine(std::int64_t ms) const
    {
        return std::format("SELFTEST {} DONE pass={} fail={} skip={} ms={}", kMod, Count(Result::Pass), Count(Result::Fail),
                           Count(Result::Skip), ms);
    }

    std::string Report::Line(const Step& step)
    {
        auto line = std::format("SELFTEST {} {} {}", kMod, step.step, ResultWord(step.result));
        if (!step.detail.empty()) line += " " + step.detail;
        return line;
    }

    std::string Report::Json(const Step& step)
    {
        nlohmann::json json{ { "step", step.step }, { "result", std::string(ResultJsonWord(step.result)) } };
        if (!step.detail.empty()) json["detail"] = step.detail;
        return json.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }

    Step HitVerdict(std::string_view kind, const KindCount& count, std::string_view shownAs, std::string_view expected)
    {
        const auto step = std::format("hit-{}", kind);
        if (count.hits == 0) {
            return { step, Result::Fail,
                     count.sent ? "no hit reached the game's health-damage call, not even the one the step sent itself after the projectile missed"
                                : "no hit reached the game's health-damage call (did the target stand in the open, in front?)" };
        }
        // a hit the step had to send is said, so a PASS never hides that the projectile missed
        const auto hits = Plural(count.hits, "hit", "hits") + (count.sent ? " (the projectile missed; the step sent the spell's hit itself)" : "");
        if (count.numbers == 0) {
            return { step, Result::Fail,
                     std::format("{}, no number drawn ({} queued): the 0.4.2 fault", hits, count.queued) };
        }
        if (count.confirmed < count.numbers) {
            return { step, Result::Fail,
                     std::format("{}, {} drawn, but only {} found in the overlay's movie", hits, Plural(count.numbers, "number", "numbers"),
                                 count.confirmed) };
        }
        if (!expected.empty() && shownAs != expected) {
            return { step, Result::Fail,
                     std::format("{}, {} in the overlay, but coloured as {}, not {}", hits, Plural(count.numbers, "number", "numbers"), shownAs, expected) };
        }
        return { step, Result::Pass,
                 std::format("{}, {} in the overlay, coloured as {}", hits, Plural(count.numbers, "number", "numbers"), shownAs) };
    }

    Step HealVerdict(const KindCount& count, std::string_view shownAs)
    {
        if (count.queued == 0) return { "heal", Result::Fail, "the health given back wasn't seen as healing" };
        if (count.numbers == 0) return { "heal", Result::Fail, std::format("{} healing queued, no number drawn", count.queued) };
        if (count.confirmed < count.numbers) {
            return { "heal", Result::Fail, std::format("{} healing drawn, but only {} found in the overlay's movie", count.numbers, count.confirmed) };
        }
        if (shownAs != "healing") return { "heal", Result::Fail, std::format("a number was drawn, but coloured as {}, not healing", shownAs) };
        return { "heal", Result::Pass, std::format("{} in the overlay, coloured as healing", Plural(count.numbers, "healing number", "healing numbers")) };
    }

    Step CritVerdict(const LastHitCount& count)
    {
        const auto seen = std::format("{} weapon {}, {} last-hit {} read, {} matched, {} critical", count.weaponHits,
                                      count.weaponHits == 1 ? "hit" : "hits", count.read, count.read == 1 ? "record" : "records", count.matched,
                                      count.critical);
        if (count.matched > 0) return { "hit-critical", Result::Pass, "the game's last-hit record matched: " + seen };
        if (count.weaponHits == 0) return { "hit-critical", Result::Skip, "no weapon hit landed, so there was no record to match" };
        return { "hit-critical", Result::Skip,
                 "can't prove it here: the test's swing is simulated, so the game kept no record of it (" + seen +
                     "); a real swing's 'last-hit record' log line does" };
    }

    Step NumbersVerdict(const KindCount& total)
    {
        const auto line = std::format("{}, {} queued, {} drawn, {} read back from the movie", Plural(total.hits, "hit", "hits"),
                                      total.queued, total.numbers, total.confirmed);
        if (total.hits == 0) return { "numbers", Result::Fail, "no hits at all: " + line };
        if (total.numbers == 0) return { "numbers", Result::Fail, "hits > 0, numbers = 0 (the 0.4.2 case): " + line };
        if (total.confirmed < total.numbers) return { "numbers", Result::Fail, line };
        return { "numbers", Result::Pass, line };
    }

    Step ThreadVerdict(const FrameCount& frames)
    {
        std::string others;
        for (std::size_t i = 0; i < frames.otherThreads.size(); ++i) others += std::format("{}{}", i ? ", " : "", frames.otherThreads[i]);
        const auto line = std::format("{} on the game thread ({}), {} on other threads{}, {} drawn; {} snapshots prepared on the game thread",
                                      Plural(frames.onGameThread, "overlay update", "overlay updates"), frames.gameThread,
                                      frames.elsewhere, others.empty() ? std::string() : " (" + others + ")", frames.drawn, frames.prepared);
        if (frames.onGameThread + frames.elsewhere == 0) return { "threads", Result::Fail, "the overlay got no updates during the test" };
        if (frames.drawn == 0) return { "threads", Result::Fail, line + ": none drawn" };
        if (frames.prepared == 0) return { "threads", Result::Fail, line + ": the game thread prepared none" };
        return { "threads", Result::Pass, line };
    }

    std::optional<GlyphProbe> ParseGlyphProbe(std::string_view answer, std::size_t characters)
    {
        const auto halves = Split(answer, '#');
        if (halves.size() != 2) return std::nullopt;
        const auto inFont = Split(halves[0], ';');
        const auto noFont = Split(halves[1], ';');
        if (characters == 0 || inFont.size() != characters + 1 || noFont.size() != characters) return std::nullopt;
        GlyphProbe probe;
        for (std::size_t i = 0; i < inFont.size(); ++i) {
            const auto glyph = ParseGlyph(inFont[i]);
            if (!glyph) return std::nullopt;
            if (i + 1 == inFont.size()) {
                probe.missing = *glyph;
            } else {
                probe.inFont.push_back(*glyph);
            }
        }
        for (const auto text : noFont) {
            const auto glyph = ParseGlyph(text);
            if (!glyph) return std::nullopt;
            probe.noFont.push_back(*glyph);
        }
        return probe;
    }

    std::u32string LabelCharacters(std::string_view labelsJson)
    {
        std::u32string characters;
        const auto json = nlohmann::json::parse(labelsJson, nullptr, false);
        if (!json.is_object()) return characters;
        for (const auto& [key, value] : json.items()) {
            if (!value.is_string()) continue;
            for (const char32_t c : Decode(value.get<std::string>())) {
                if (c == U' ' || c < 0x20) continue;
                if (characters.find(c) == std::u32string::npos) characters += c;
            }
        }
        std::sort(characters.begin(), characters.end());
        return characters;
    }

    std::string Utf8(std::u32string_view text)
    {
        std::string out;
        for (const char32_t c : text) AppendUtf8(out, c);
        return out;
    }

    Step GlyphVerdict(std::string_view language, std::string_view font, std::u32string_view characters, std::string_view answer)
    {
        const auto step = std::format("font-{}", language);
        if (characters.empty()) return { step, Result::Fail, "no label text in this language" };
        const auto probe = ParseGlyphProbe(answer, characters.size());
        if (!probe) {
            return { step, Result::Fail,
                     answer.empty() ? std::string("the overlay didn't answer the probe (an older DovahDamage.swf?)")
                                    : std::format("the overlay's answer wasn't readable: {}", answer.substr(0, 60)) };
        }
        const auto count = static_cast<std::uint32_t>(characters.size());
        const bool boxes = probe->missing.box.has_value();
        std::vector<std::size_t> blank;
        std::vector<std::size_t> missingLike;
        bool allStandIn = true;
        for (std::size_t i = 0; i < characters.size(); ++i) {
            const auto& glyph = probe->inFont[i];
            if (!(glyph.width > 0.0)) blank.push_back(i);
            else if (Same(glyph, probe->missing)) missingLike.push_back(i);
            if (!Same(glyph, probe->noFont[i]) || !(probe->noFont[i].width > 0.0)) allStandIn = false;
        }
        const auto how = boxes ? "glyph bounds" : "widths only";
        if (blank.size() == characters.size()) {
            return { step, Result::Fail, std::format("nothing drew in {}: is the font in DovahDamage.swf?", font) };
        }
        if (allStandIn) {
            return { step, Result::Fail, std::format("{} characters drew the same as in a font the movie doesn't have: {} wasn't used", count, font) };
        }
        if (!blank.empty()) {
            return { step, Result::Fail,
                     std::format("{} of {} characters drew nothing in {}: {}", blank.size(), count, font, Listed(characters, blank)) };
        }
        if (!missingLike.empty()) {
            // With the ink bounds a match is a missing glyph. With widths alone, a font whose glyphs share one
            // width (CJK) can match the missing glyph's width without missing anything.
            if (boxes || !(probe->missing.width > 0.0)) {
                return { step, Result::Fail,
                         std::format("{} of {} characters drew as a missing glyph in {}: {}", missingLike.size(), count, font,
                                     Listed(characters, missingLike)) };
            }
            return { step, Result::Skip,
                     std::format("can't tell: {} of {} characters in {} are as wide as a missing glyph ({:.1f}), and the bounds aren't available",
                                 missingLike.size(), count, font, probe->missing.width) };
        }
        return { step, Result::Pass, std::format("{} characters drew in {}, none missing ({})", count, font, how) };
    }

    Step ApiVerdict(const ApiCheck& check, std::uint32_t testHits)
    {
        if (!check.found) return { "api", Result::Fail, "DovahDamage_RequestApi(2) returned nothing" };
        if (testHits == 0) return { "api", Result::Skip, "the target took no hits, so there's no fight to look for" };
        if (!check.actorFound) return { "api", Result::Fail, "GetActor doesn't know the target" };
        const auto line = std::format("GetActor: {} hits taken, {:.0f} damage; GetTotals +{} hits; GetSaveTotals +{} hits; the test landed {}",
                                      check.hitsTaken, check.taken, check.totalsGained, check.saveHitsGained, testHits);
        const bool ok = check.hitsTaken >= testHits && check.taken > 0.0 && check.totalsGained >= testHits && check.saveHitsGained >= testHits;
        return { "api", ok ? Result::Pass : Result::Fail, line };
    }

    CombatPart CombatCleanup(const CombatCount& count)
    {
        CombatPart part;
        const bool calm = !count.playerFighting && count.followersFighting == 0;
        if (calm) part.done = "party out of combat";
        if (count.drawnIn > 0) {
            part.problems.push_back(std::format("{} drawn into a fight with the skeever (stopped); it should draw no one in",
                                                Plural(count.drawnIn, "actor", "actors")));
        }
        if (count.stillOnSkeever) part.problems.push_back(std::format("a fight on the skeever outlasted the {:.0f} s wait", kCalmSeconds));
        std::vector<std::string> notes;
        if (count.fights > 0) notes.push_back(std::format("{} on the skeever ended by the test", Plural(count.fights, "fight", "fights")));
        if (count.nearby > 0) {
            notes.push_back(std::format("{} fighting nearby turned on the skeever (stopped; not the test's)", Plural(count.nearby, "actor", "actors")));
        }
        if (!calm && !count.stillOnSkeever) {
            std::string who;
            if (count.playerFighting) who = "the player";
            if (count.followersFighting > 0) {
                who += (who.empty() ? "" : " and ") + Plural(count.followersFighting, "follower", "followers");
            }
            notes.push_back(std::format("still in combat after {:.0f} s with something else: {}{}", static_cast<double>(count.waitedMs) / 1000.0,
                                        who, count.fightingBefore ? " (in combat before the test)" : ""));
        }
        for (const auto& note : notes) part.note += (part.note.empty() ? "" : "; ") + note;
        return part;
    }

    CleanupLine CleanupDetail(const std::vector<std::string>& problems, const std::vector<std::string>& done, std::string_view note,
                              std::uint32_t hits)
    {
        std::string line;
        for (const auto& problem : problems) line += (line.empty() ? "" : "; ") + problem;
        std::string did;
        for (const auto& item : done) did += (did.empty() ? "" : ", ") + item;
        if (did.empty() && problems.empty()) did = "nothing to clean up";
        if (!did.empty()) line += (line.empty() ? "" : "; ") + did;
        if (!note.empty()) line += "; " + std::string(note);
        CleanupLine result{ line, line };
        if (hits > 0) {
            result.full += std::format("; not undone: {} test {} in this save's record", hits, hits == 1 ? "hit stays" : "hits stay");
            if (result.full.size() <= kDetailLimit) result.shown = result.full;
        }
        return result;
    }
}
