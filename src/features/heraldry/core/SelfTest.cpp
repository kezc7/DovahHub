#include "core/SelfTest.h"

#include <cctype>
#include <exception>
#include <format>

#include "core/ArmsStore.h"

namespace dovah::selftest
{
    namespace
    {
        std::string OneLine(std::string_view a_text)
        {
            std::string out;
            out.reserve(a_text.size());
            for (const char c : a_text) out += (c == '\r' || c == '\n') ? ' ' : c;
            return out;
        }
    }

    std::string_view Word(Result a_result)
    {
        switch (a_result) {
        case Result::Pass: return "PASS";
        case Result::Fail: return "FAIL";
        default: return "SKIP";
        }
    }

    std::string_view JsonWord(Result a_result)
    {
        switch (a_result) {
        case Result::Pass: return "pass";
        case Result::Fail: return "fail";
        default: return "skip";
        }
    }

    std::string Line(std::string_view a_step, Result a_result, std::string_view a_detail)
    {
        auto line = std::format("SELFTEST {} {} {}", kMod, a_step, Word(a_result));
        if (!a_detail.empty()) line += " " + OneLine(a_detail);
        return line;
    }

    std::string StepJson(std::string_view a_step, Result a_result, std::string_view a_detail)
    {
        return std::format(R"({{"step":"{}","result":"{}","detail":"{}"}})", JsonEscape(a_step), JsonWord(a_result), JsonEscape(OneLine(a_detail)));
    }

    void Tally::Add(Result a_result)
    {
        if (a_result == Result::Pass) ++pass;
        else if (a_result == Result::Fail) ++fail;
        else ++skip;
    }

    std::string DoneLine(const Tally& a_tally, std::uint64_t a_ms)
    {
        return std::format("SELFTEST {} DONE pass={} fail={} skip={} ms={}", kMod, a_tally.pass, a_tally.fail, a_tally.skip, a_ms);
    }

    std::optional<std::string> GroundFace(bool a_hasFace, std::string_view a_shown, const std::optional<std::string>& a_want)
    {
        const auto norm = [](std::string_view a_path) {
            std::string out(a_path);
            for (auto& c : out) c = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return out;
        };
        if (!a_want) return std::string("it fell, but your arms' painted texture isn't drawn to compare its face with");
        if (!a_hasFace) return std::format("it lay on the ground 3 s with no face (its 3D has no shape \"ShieldFace\"), not your arms ({})", *a_want);
        if (norm(a_shown) == norm(*a_want)) return std::nullopt;
        return std::format("it lay on the ground 3 s showing {}, not your arms ({})", a_shown.empty() ? std::string_view("no texture") : a_shown, *a_want);
    }

    Outcome WithoutHub(bool a_noticeShown)
    {
        if (!a_noticeShown) return { Result::Fail, "DovahHub isn't installed, and the player was never told in game that the editor needs it" };
        return { Result::Skip, "DovahHub isn't installed: the editor and settings need it, and the player was told once in game. "
                               "The steps in the world run without it" };
    }

    Run::Run(std::vector<Step> a_steps, Sinks a_sinks, std::uint32_t a_budgetMs) :
        _steps(std::move(a_steps)), _sinks(std::move(a_sinks)), _budget(a_budgetMs)
    {}

    void Run::Report(const std::string& a_step, Result a_result, std::string_view a_detail)
    {
        _tally.Add(a_result);
        if (_sinks.line) _sinks.line(Line(a_step, a_result, a_detail));
        if (_sinks.step) _sinks.step(StepJson(a_step, a_result, a_detail));
    }

    void Run::Stop(std::string_view a_why)
    {
        if (_stopped.empty()) _stopped = a_why.empty() ? std::string("stopped") : std::string(a_why);
    }

    bool Run::Tick(std::uint64_t a_nowMs)
    {
        if (_done) return false;
        if (!_start) {
            _start = a_nowMs;
            _stepStart = a_nowMs;
        }
        while (_at < _steps.size()) {
            auto&      step = _steps[_at];
            const bool late = a_nowMs - *_start >= _budget;
            if ((late || !_stopped.empty()) && !step.always) {
                Report(step.name, Result::Skip, _stopped.empty() ? "out of time" : _stopped);
                ++_at;
                _stepStart = a_nowMs;
                continue;
            }
            const auto            in = static_cast<std::uint32_t>(a_nowMs - _stepStart);
            std::optional<Outcome> outcome;
            try {
                if (step.poll) outcome = step.poll(in);
                else outcome = Outcome{ Result::Skip, "not built" };
            } catch (const std::exception& e) {
                outcome = Outcome{ Result::Fail, std::string("threw: ") + e.what() };
            } catch (...) {
                outcome = Outcome{ Result::Fail, "threw" };
            }
            if (!outcome && in >= step.timeoutMs) outcome = Outcome{ Result::Fail, std::format("timed out after {} s", (step.timeoutMs + 999) / 1000) };
            if (!outcome) return true;  // again next frame
            Report(step.name, outcome->result, outcome->detail);
            ++_at;
            _stepStart = a_nowMs;
            return true;  // the next step begins on the next frame
        }
        _done = true;
        if (_sinks.line) _sinks.line(DoneLine(_tally, a_nowMs - *_start));
        return false;
    }

    std::string FlagOff(std::string_view a_ini)
    {
        std::string out;
        out.reserve(a_ini.size());
        while (!a_ini.empty()) {
            const auto       end = a_ini.find('\n');
            std::string_view line = a_ini.substr(0, end == std::string_view::npos ? a_ini.size() : end + 1);
            a_ini.remove_prefix(line.size());
            // key and value, spaces around either allowed; anything else on the line is kept as it was
            const auto eq = line.find('=');
            if (eq != std::string_view::npos) {
                auto key = line.substr(0, eq);
                while (!key.empty() && (key.front() == ' ' || key.front() == '\t')) key.remove_prefix(1);
                while (!key.empty() && (key.back() == ' ' || key.back() == '\t')) key.remove_suffix(1);
                auto at = eq + 1;
                while (at < line.size() && (line[at] == ' ' || line[at] == '\t')) ++at;
                if (key == "bSelfTest" && at < line.size() && line[at] == '1') {
                    out.append(line.substr(0, at));
                    out += '0';
                    out.append(line.substr(at + 1));
                    continue;
                }
            }
            out.append(line);
        }
        return out;
    }

    std::optional<std::pair<std::uint32_t, std::uint32_t>> DdsSize(std::span<const std::uint8_t> a_bytes)
    {
        // "DDS ", then the header: its size (124), flags, height, width
        if (a_bytes.size() < 20 || a_bytes[0] != 'D' || a_bytes[1] != 'D' || a_bytes[2] != 'S' || a_bytes[3] != ' ') return std::nullopt;
        const auto u32 = [&](std::size_t a_at) {
            return static_cast<std::uint32_t>(a_bytes[a_at]) | static_cast<std::uint32_t>(a_bytes[a_at + 1]) << 8 | static_cast<std::uint32_t>(a_bytes[a_at + 2]) << 16 |
                   static_cast<std::uint32_t>(a_bytes[a_at + 3]) << 24;
        };
        if (u32(4) != 124) return std::nullopt;
        return std::pair{ u32(16), u32(12) };
    }
}
