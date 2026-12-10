#include "core/SelfTest.h"

#include <algorithm>
#include <format>

#include "core/Json.h"

namespace keepsakes::selftest
{
    std::string_view Word(Result a_result)
    {
        switch (a_result) {
        case Result::Pass: return "PASS";
        case Result::Fail: return "FAIL";
        case Result::Skip: return "SKIP";
        }
        return "FAIL";
    }

    std::string_view Json(Result a_result)
    {
        switch (a_result) {
        case Result::Pass: return "pass";
        case Result::Fail: return "fail";
        case Result::Skip: return "skip";
        }
        return "fail";
    }

    std::size_t IndexOf(std::string_view a_step)
    {
        const auto it = std::ranges::find(kSteps, a_step, &Step::id);
        return static_cast<std::size_t>(it - kSteps.begin());
    }

    std::string Detail(std::string_view a_text)
    {
        constexpr std::size_t kMax = 197;  // 200 with the "..."
        std::string           out;
        out.reserve(std::min(a_text.size(), kMax + 3));
        for (const char c : a_text) {
            const char d = c == '\r' || c == '\n' || c == '\t' ? ' ' : c;
            if (d == ' ' && (out.empty() || out.back() == ' ')) continue;
            out += d;
        }
        while (!out.empty() && out.back() == ' ') out.pop_back();
        if (out.size() <= kMax) return out;
        std::size_t cut = kMax;
        while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut;  // not inside a UTF-8 character
        out.resize(cut);
        while (!out.empty() && out.back() == ' ') out.pop_back();
        return out + "...";
    }

    std::string Line(std::string_view a_step, Result a_result, std::string_view a_detail)
    {
        const auto detail = Detail(a_detail);
        return std::format("SELFTEST {} {} {}{}{}", kMod, a_step, Word(a_result), detail.empty() ? "" : " ", detail);
    }

    std::string DoneLine(std::uint32_t a_pass, std::uint32_t a_fail, std::uint32_t a_skip, std::uint64_t a_ms)
    {
        return std::format("SELFTEST {} DONE pass={} fail={} skip={} ms={}", kMod, a_pass, a_fail, a_skip, a_ms);
    }

    std::string StepJson(std::string_view a_step, Result a_result, std::string_view a_detail)
    {
        auto v = json::Value::Obj();
        v.Set("step", json::Value::Str(std::string(a_step)));
        v.Set("result", json::Value::Str(std::string(Json(a_result))));
        v.Set("detail", json::Value::Str(Detail(a_detail)));
        return v.Dump();
    }

    bool HasPlaceholder(std::string_view a_text)
    {
        for (std::size_t i = a_text.find('{'); i != std::string_view::npos; i = a_text.find('{', i + 1)) {
            std::size_t j = i + 1;
            while (j < a_text.size() && a_text[j] >= '0' && a_text[j] <= '9') ++j;
            if (j > i + 1 && j < a_text.size() && a_text[j] == '}') return true;
        }
        return false;
    }

    RunInfo ParseRun(std::string_view a_json)
    {
        RunInfo info;
        if (const auto v = json::Parse(a_json)) {
            if ((*v)["runId"].IsString()) info.runId = (*v)["runId"].AsString();
            if ((*v)["lang"].IsString()) info.lang = (*v)["lang"].AsString();
            info.hubOpen = (*v)["hubOpen"].AsBool(false);
        }
        return info;
    }

    std::string Report::Add(std::string_view a_step, Result a_result, std::string_view a_detail)
    {
        _entries.push_back({ std::string(a_step), a_result, Detail(a_detail) });
        return Line(a_step, a_result, a_detail);
    }

    std::uint32_t Report::Count(Result a_result) const
    {
        return static_cast<std::uint32_t>(std::ranges::count(_entries, a_result, &Entry::result));
    }

    bool Report::Has(std::string_view a_step) const { return std::ranges::any_of(_entries, [&](const Entry& e) { return e.step == a_step; }); }
}
