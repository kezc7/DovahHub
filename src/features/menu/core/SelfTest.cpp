#include "features/menu/core/SelfTest.h"

#include "features/menu/core/Json.h"

#include <algorithm>
#include <format>

namespace DovahMenu::Core::SelfTest
{
    const char* Word(Result a_result)
    {
        switch (a_result) {
        case Result::Pass: return "PASS";
        case Result::Fail: return "FAIL";
        default: return "SKIP";
        }
    }

    const char* JsonWord(Result a_result)
    {
        switch (a_result) {
        case Result::Pass: return "pass";
        case Result::Fail: return "fail";
        default: return "skip";
        }
    }

    std::string StepName(std::string_view a_text)
    {
        std::string out;
        for (const char c : a_text.substr(0, kStepMax)) {
            const bool allowed = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
            out.push_back(allowed ? c : '_');
        }
        return out.empty() ? std::string("_") : out;
    }

    std::string OneLine(std::string_view a_text)
    {
        std::string out;
        for (const char c : a_text) {
            const auto byte = static_cast<unsigned char>(c);
            const char put = byte < 0x20 || byte == 0x7F ? ' ' : c;
            if (put == ' ' && (out.empty() || out.back() == ' ')) {
                continue;  // no leading or doubled spaces
            }
            out.push_back(put);
        }
        while (!out.empty() && out.back() == ' ') {
            out.pop_back();
        }
        if (out.size() > kDetailMax) {
            // Cut at 197 bytes, or before the UTF-8 character that would be split there.
            std::size_t end = kDetailMax - 3;
            std::size_t lead = end;
            while (lead > 0 && (static_cast<unsigned char>(out[lead - 1]) & 0xC0) == 0x80) {
                --lead;
            }
            if (lead > 0) {
                const auto first = static_cast<unsigned char>(out[lead - 1]);
                const std::size_t length = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : first >= 0xC0 ? 2 : 1;
                if (lead - 1 + length > end) {
                    end = lead - 1;
                }
            }
            out.resize(end);
            out += "...";
        }
        return out;
    }

    std::string Report::Add(std::string_view a_step, Result a_result, std::string_view a_detail)
    {
        Step step{ StepName(a_step), a_result, OneLine(a_detail) };
        auto line = std::format("SELFTEST {} {} {}", m_mod, step.name, Word(a_result));
        if (!step.detail.empty()) {
            line += ' ';
            line += step.detail;
        }
        m_steps.push_back(std::move(step));
        return line;
    }

    std::string Report::Done(std::uint64_t a_ms) const
    {
        return std::format("SELFTEST {} DONE pass={} fail={} skip={} ms={}", m_mod, Count(Result::Pass), Count(Result::Fail),
                           Count(Result::Skip), a_ms);
    }

    std::string Report::StepJson(const Step& a_step)
    {
        return Json(Json::Object{ { "step", a_step.name }, { "result", JsonWord(a_step.result) }, { "detail", a_step.detail } }).dump();
    }

    int Report::Count(Result a_result) const
    {
        int count = 0;
        for (const auto& step : m_steps) {
            count += step.result == a_result ? 1 : 0;
        }
        return count;
    }

    std::vector<PlannedStep> Plan(const std::vector<Entry>& a_listed, const PlanOptions& a_options)
    {
        std::vector<PlannedStep> steps;
        steps.push_back({ "open", {}, {} });
        for (const auto& entry : a_listed) {
            PlannedStep step{ StepName("launch." + entry.id), entry.id, {} };
            if (a_options.hostedByDovahHub && ToLower(entry.id) == "dovahhub") {
                step.skip = "DovahHub is running this test, and its own test opens its window";
            } else if (entry.method == OpenMethod::None) {
                step.skip = "DovahMenu has no way to open it";
            } else if (entry.method == OpenMethod::MagelightListed) {
                step.skip = "it opens only from Magelight's own list (PageUp)";  // DHUB-214
            }
            steps.push_back(std::move(step));
        }
        for (const auto& [id, why] : a_options.absent) {
            steps.push_back({ StepName("launch." + id), id, why });
        }
        steps.push_back({ "hotkey", {}, a_options.hotkeySkip });
        steps.push_back({ "close", {}, {} });
        steps.push_back({ "pad", {}, {} });
        return steps;
    }

    bool PressEscAgain(int a_escPresses, std::string_view a_opened, const OpenCheck::Seen& a_now)
    {
        if (a_escPresses >= 2 || a_opened.empty()) {
            return false;
        }
        if (a_opened == OpenCheck::kMagelightPage) {
            return a_now.otherUIMode;
        }
        return std::find(a_now.menus.begin(), a_now.menus.end(), a_opened) != a_now.menus.end();
    }

    std::vector<std::string> Strays(const std::vector<std::string>& a_before, const std::vector<std::string>& a_now, std::string_view a_opened)
    {
        std::vector<std::string> strays;
        for (const auto& menu : a_now) {
            if (OpenCheck::Ignored(menu) || menu == a_opened || menu == "PrismaUI_FocusMenu" ||
                std::find(a_before.begin(), a_before.end(), menu) != a_before.end()) {
                continue;
            }
            strays.push_back(menu);
        }
        return strays;
    }

    Verdict JudgeKey(const KeyRun& a_run)
    {
        if (!a_run.started) {
            return { Result::Fail, "DovahMenu could not start the press (it wasn't open, or was busy)" };
        }
        if (!a_run.answered) {
            return { Result::Fail, std::format("the press never finished within {} ms", a_run.waitedMs) };
        }
        if (!a_run.sent) {
            return { Result::Fail, "the key wasn't pressed: " + a_run.detail };
        }
        if (!a_run.seen) {
            return { Result::Fail, "the key went into the game's input, but no listener on its input dispatcher got it" };
        }
        if (!a_run.inFront.empty()) {
            return { Result::Fail, std::format("F13 reached the game's input listeners {} ms after DovahMenu closed, but {} was still in front of the game, "
                                               "so a mod that ignores keys in menus would have missed it", a_run.seenMs, a_run.inFront) };
        }
        return { Result::Pass, std::format("F13 reached the game's input listeners {} ms after DovahMenu closed, with nothing in front of the game "
                                           "(the path a Hotkeys pick takes)", a_run.seenMs) };
    }

    Verdict Judge(const ModRun& a_run)
    {
        std::string how;
        switch (a_run.method) {
        case OpenMethod::Callback: how = "its callback ran"; break;
        case OpenMethod::MagelightUIMode: how = "Magelight gave its page UI mode"; break;
        case OpenMethod::MagelightToggleVisible: how = "Magelight showed its HUD view"; break;
        case OpenMethod::RelayKey: how = "DovahMenu pressed " + (a_run.relay.empty() ? std::string("its key") : a_run.relay); break;
        case OpenMethod::PapyrusRoute: how = "DovahMenu made its own open calls"; break;
        default: how = "nothing opened it"; break;
        }
        const std::string code = a_run.code.empty() ? std::string("no code") : a_run.code;
        // DMN-32: a menu the step had to close itself (the Journal a late Esc opened) is said, whatever the result.
        std::string strays;
        for (const auto& menu : a_run.closedStrays) {
            strays += (strays.empty() ? "" : ", ") + menu;
        }
        const std::string tail = strays.empty() ? std::string() : "; DovahMenu then closed " + strays + ", which the test had left open";
        const auto back = [&] { return a_run.backMs >= 0 ? std::format("the game had its input back {} ms later", a_run.backMs) : std::string(); };
        const auto left = [&] {
            return a_run.stillOpen.empty() ? std::string("the game did not get its input back") : a_run.stillOpen + " was still open";
        };

        if (!a_run.answered) {
            return { Result::Fail, "the launch never answered (DovahMenu did not close, or the mod did not run)" + tail };
        }
        if (!a_run.accepted) {
            return { Result::Fail, std::format("the launch failed ({})", code) + (a_run.why.empty() ? std::string() : ": " + a_run.why) + tail };
        }
        if (a_run.method == OpenMethod::MagelightToggleVisible || a_run.checkedByLauncher) {
            // A HUD view or an overlay opens no menu: the launcher asked Magelight (IsVisible), or the mod itself
            // (DMN-34), after opening it.
            const bool hud = a_run.method == OpenMethod::MagelightToggleVisible;
            const std::string said = hud ? " (Magelight said it was visible)" : " (the mod said it was showing)";
            if (a_run.closedBy.empty()) {
                return { Result::Fail, how + said + ", but " + (hud ? "hiding it again" : "closing it with its own close calls") + " failed" + tail };
            }
            if (a_run.backMs < 0) {
                return { Result::Fail, how + said + " and closed it again (" + a_run.closedBy + "), but " + left() + tail };
            }
            return { Result::Pass, how + said + ", then " + (hud ? "hid it again" : "closed it with " + a_run.closedBy) + "; " + back() + tail };
        }
        if (a_run.opened.empty()) {
            return { Result::Fail, std::format("{} ({}), but no menu opened within {} ms", how, code, a_run.waitedMs) + tail };
        }
        const auto opened = std::format("{}; {} opened {} ms later", how, a_run.opened, a_run.openedMs < 0 ? 0 : a_run.openedMs);
        if (a_run.backMs < 0) {
            return { Result::Fail, opened + (a_run.closedBy.empty() ? std::string() : ", closed with " + a_run.closedBy) + ", but " + left() + tail };
        }
        return { Result::Pass, opened + (a_run.closedBy.empty() ? std::string(", and closed by itself") : ", closed with " + a_run.closedBy) + "; " + back() + tail };
    }
}
