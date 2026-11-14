#pragma once
// DHUB-74: the suite self-test behind DovahHub_API.h's RegisterSelfTest, ReportSelfTestStep and FinishSelfTest.
// Who has a self-test, the order a run takes, one module's turn at a time, the time-out, the step lines and the
// totals. No game types and no clock of its own (every call is given the time), so the native tests can drive a
// whole run; SelfTestHost.cpp starts the modules on the game thread and writes the lines.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <ctime>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "third_party/nlohmann/json.hpp"

namespace DovahHub::SelfTest
{
    using ModuleId = std::uint32_t;
    using StartFn = void (*)(const char* runJson, void* user);

    // DovahHub's own checks: not a registered module, so not a ModuleId the registry hands out (it counts up
    // from 1). Always the first of a run.
    inline constexpr ModuleId kHostModule = 0xFFFFFFFFu;
    inline constexpr std::string_view kHostName = "dovahhub";
    inline constexpr std::int64_t kTimeoutMs = 180 * 1000;
    inline constexpr std::size_t kMaxStepName = 48;
    inline constexpr std::size_t kMaxDetail = 200;
    // DHUB-114: how long after a turn ends the host waits before looking for menus it left open (a closing Esc can
    // open the Journal a few frames later).
    inline constexpr std::int64_t kMenuSettleMs = 500;
    inline constexpr std::string_view kJournalMenu = "Journal Menu";

    enum class Outcome { Pass, Fail, Skip };
    // The answers, as DovahHub_API.h's Result names them.
    enum class Status { Ok, InvalidArgument, InvalidModule, Duplicate, NotReady };

    inline const char* OutcomeName(Outcome a_outcome)
    {
        return a_outcome == Outcome::Pass ? "PASS" : a_outcome == Outcome::Fail ? "FAIL" : "SKIP";
    }

    inline bool IsStepName(std::string_view a_step)
    {
        if (a_step.empty() || a_step.size() > kMaxStepName) return false;
        return std::all_of(a_step.begin(), a_step.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.'; });
    }

    // One line, at most kMaxDetail bytes, never cut inside a UTF-8 character.
    inline std::string CleanDetail(std::string_view a_detail)
    {
        std::string out;
        out.reserve((std::min)(a_detail.size(), kMaxDetail));
        bool space = false;
        for (const unsigned char c : a_detail) {
            if (c < 0x20 || c == 0x7F) {
                space = !out.empty();
                continue;
            }
            if (c == ' ') {
                space = !out.empty();
                continue;
            }
            if (space) out.push_back(' ');
            space = false;
            out.push_back(static_cast<char>(c));
        }
        if (out.size() > kMaxDetail) {
            std::size_t cut = kMaxDetail;
            while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) --cut;
            out.resize(cut);
            while (!out.empty() && out.back() == ' ') out.pop_back();
        }
        return out;
    }

    struct Step
    {
        std::string step;
        Outcome outcome = Outcome::Pass;
        std::string detail;
    };

    // {"step":"recruit","result":"pass"|"fail"|"skip","detail":"short reason"}; why says what's wrong.
    inline std::optional<Step> ParseStep(std::string_view a_json, std::string& a_why)
    {
        const auto json = nlohmann::json::parse(a_json.begin(), a_json.end(), nullptr, false);
        if (json.is_discarded() || !json.is_object()) {
            a_why = "not a JSON object";
            return std::nullopt;
        }
        Step out;
        const auto step = json.find("step");
        if (step == json.end() || !step->is_string() || !IsStepName(step->get_ref<const std::string&>())) {
            a_why = "\"step\" must be 1 to 48 letters, digits, '-', '_' or '.'";
            return std::nullopt;
        }
        out.step = step->get<std::string>();
        const auto result = json.find("result");
        std::string name = result != json.end() && result->is_string() ? result->get<std::string>() : std::string{};
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (name == "pass") {
            out.outcome = Outcome::Pass;
        } else if (name == "fail") {
            out.outcome = Outcome::Fail;
        } else if (name == "skip") {
            out.outcome = Outcome::Skip;
        } else {
            a_why = "\"result\" must be \"pass\", \"fail\" or \"skip\"";
            return std::nullopt;
        }
        if (const auto detail = json.find("detail"); detail != json.end() && !detail->is_null()) {
            if (!detail->is_string()) {
                a_why = "\"detail\" must be text";
                return std::nullopt;
            }
            out.detail = CleanDetail(detail->get_ref<const std::string&>());
        }
        return out;
    }

    // SELFTEST <mod> <step> PASS|FAIL|SKIP <detail>
    inline std::string StepLine(std::string_view a_module, const Step& a_step)
    {
        std::string line = "SELFTEST " + std::string(a_module) + " " + a_step.step + " " + OutcomeName(a_step.outcome);
        if (!a_step.detail.empty()) line += " " + a_step.detail;
        return line;
    }

    struct Totals
    {
        int pass = 0;
        int fail = 0;
        int skip = 0;
        void Add(Outcome a_outcome) { (a_outcome == Outcome::Pass ? pass : a_outcome == Outcome::Fail ? fail : skip) += 1; }
        bool operator==(const Totals&) const = default;
    };

    // SELFTEST <mod> DONE pass=N fail=N skip=N ms=N
    inline std::string DoneLine(std::string_view a_module, const Totals& a_totals, std::int64_t a_ms)
    {
        return "SELFTEST " + std::string(a_module) + " DONE pass=" + std::to_string(a_totals.pass) + " fail=" + std::to_string(a_totals.fail) +
               " skip=" + std::to_string(a_totals.skip) + " ms=" + std::to_string((std::max<std::int64_t>)(a_ms, 0));
    }

    // 20261112-101500 from a local time.
    inline std::string RunId(const std::tm& a_local)
    {
        char text[32]{};
        std::strftime(text, sizeof(text), "%Y%m%d-%H%M%S", &a_local);
        return text;
    }

    inline std::string Lower(std::string_view a_text)
    {
        std::string out(a_text);
        std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    }

    // DHUB-114: a game menu open when a turn's menu check runs, and whether it pauses the game.
    struct OpenMenu
    {
        std::string name;
        bool pauses = false;
    };

    // Never blamed on a module: the player's console, and the game's own loading, fading and main-menu screens.
    inline bool NeverLeftOpen(std::string_view a_name)
    {
        return a_name == "Console" || a_name == "Loading Menu" || a_name == "Fader Menu" || a_name == "Main Menu" || a_name == "Mist Menu";
    }

    // The menus a module left open: the Journal Menu or any menu that pauses the game, open now but not when the run
    // started, by name, sorted.
    inline std::vector<std::string> LeftOpen(const std::vector<std::string>& a_atStart, const std::vector<OpenMenu>& a_open)
    {
        std::vector<std::string> out;
        for (const auto& menu : a_open) {
            if (menu.name.empty() || NeverLeftOpen(menu.name)) continue;
            if (!menu.pauses && menu.name != kJournalMenu) continue;
            if (std::find(a_atStart.begin(), a_atStart.end(), menu.name) != a_atStart.end()) continue;
            if (std::find(out.begin(), out.end(), menu.name) == out.end()) out.push_back(menu.name);
        }
        std::sort(out.begin(), out.end());
        return out;
    }

    // DHUB-115: how long the host waits, before a module's turn, for the player and the followers to leave combat.
    inline constexpr std::int64_t kCombatWaitMs = 10 * 1000;

    // Before each turn: is anyone fighting (one module's test can start a fight that's still on when its turn ends)?
    // Wait for it to end, up to kCombatWaitMs, then start the turn anyway so the module's own reason shows. No game
    // types: the host says who is in combat; the lines are for the run's log.
    class CombatGate
    {
    public:
        explicit CombatGate(std::int64_t a_limitMs = kCombatWaitMs) : _limitMs(a_limitMs) {}

        // True when the next turn (a_next) may start. a_fighting: who is in combat now (empty: nobody). a_leftBy: the
        // module whose turn ended last ("" before the first). a_paused: the game is paused (then a fight can't end).
        bool Clear(const std::vector<std::string>& a_fighting, std::string_view a_leftBy, std::string_view a_next, bool a_paused,
                   std::int64_t a_now, std::vector<std::string>& a_lines)
        {
            if (!_waiting) {
                if (a_fighting.empty()) return true;
                _waiting = true;
                _since = a_now;
                std::string who;
                for (const auto& name : a_fighting) who += (who.empty() ? "" : ", ") + name;
                a_lines.push_back(CleanDetail("waiting for combat to end (" +
                                              (a_leftBy.empty() ? std::string("it was on when the run started") : "left by module " + std::string(a_leftBy)) +
                                              "): " + who));
                return false;
            }
            const auto waited = (std::max<std::int64_t>)(a_now - _since, 0);
            if (a_fighting.empty()) {
                _waiting = false;
                a_lines.push_back("combat ended after " + std::to_string(waited) + " ms; module " + std::string(a_next) + "'s turn");
                return true;
            }
            if (waited >= _limitMs) {
                _waiting = false;
                a_lines.push_back("combat didn't end in " + std::to_string(_limitMs / 1000) + " s" + (a_paused ? " (the game is paused)" : "") +
                                  "; starting module " + std::string(a_next) + " anyway");
                return true;
            }
            return false;
        }

        bool Waiting() const { return _waiting; }
        void Reset() { _waiting = false; }

    private:
        std::int64_t _limitMs;
        std::int64_t _since = 0;
        bool _waiting = false;
    };

    // What a step, a finish or a time-out produced: the lines to write, in order, and the row for the page.
    struct Record
    {
        std::string module;
        std::string line;       // the SELFTEST line
        nlohmann::json row;     // {"module","step","result","detail"} or {"module","done":true,...}
    };

    struct Entry
    {
        ModuleId id = 0;
        std::string name;  // the module's id ("stable"); kHostName for DovahHub's own
        StartFn start = nullptr;
        void* user = nullptr;
    };

    // A run: DovahHub's own checks, then each registered module's by name, one at a time. Thread safe: modules
    // report from any thread. Start callbacks are never called from here; the host calls the Entry Next() returns.
    class Runner
    {
    public:
        Status Register(ModuleId a_module, std::string_view a_name, StartFn a_start, void* a_user)
        {
            if (!a_start) return Status::InvalidArgument;
            if (a_module == 0 || a_module == kHostModule || a_name.empty()) return Status::InvalidModule;
            if (Lower(a_name) == kHostName) return Status::Duplicate;  // DovahHub's own checks have that name
            std::lock_guard lock(_lock);
            if (_tests.contains(a_module)) return Status::Duplicate;
            _tests[a_module] = Entry{ a_module, std::string(a_name), a_start, a_user };
            return Status::Ok;
        }

        // A module was unregistered: it has no test any more. If it's the one running, its turn ends as a FAIL.
        std::vector<Record> Forget(ModuleId a_module, std::int64_t a_now)
        {
            std::lock_guard lock(_lock);
            _tests.erase(a_module);
            std::vector<Record> out;
            if (_running && _current && _current->id == a_module && !_closing) {
                AddStep(out, Step{ "unregistered", Outcome::Fail, "the module was unregistered during its turn" });
                TurnOver(out, a_now);
            }
            return out;
        }

        bool HasTest(ModuleId a_module) const
        {
            std::lock_guard lock(_lock);
            return _tests.contains(a_module);
        }

        // Starts a run with DovahHub's own entry (when a_host has a start) and every registered test. a_without:
        // the modules that have none, for the summary. False while one is running.
        bool Begin(std::string a_runId, const Entry& a_host, std::vector<std::string> a_without, std::int64_t a_now)
        {
            std::lock_guard lock(_lock);
            if (_running) return false;
            _runId = std::move(a_runId);
            _queue.clear();
            for (const auto& [id, entry] : _tests) _queue.push_back(entry);
            std::sort(_queue.begin(), _queue.end(), [](const Entry& a, const Entry& b) {
                const auto la = Lower(a.name), lb = Lower(b.name);
                return la != lb ? la < lb : a.id < b.id;
            });
            if (a_host.start) _queue.insert(_queue.begin(), a_host);
            std::sort(a_without.begin(), a_without.end(), [](const std::string& a, const std::string& b) { return Lower(a) < Lower(b); });
            _without = std::move(a_without);
            _current.reset();
            _closing = false;
            _last.clear();
            _rows.clear();
            _totals = {};
            _runTotals = {};
            _modulesRun = 0;
            _timedOut.clear();
            _began = a_now;
            _running = true;
            _finished = false;
            return true;
        }

        // The next module to start, now its turn (the host calls its start on the game thread), or nothing when the
        // run is over (then Finished() is true). Nothing either while a module's turn is still on.
        std::optional<Entry> Next(std::int64_t a_now)
        {
            std::lock_guard lock(_lock);
            if (!_running || _current) return std::nullopt;
            while (!_queue.empty()) {
                Entry entry = _queue.front();
                _queue.erase(_queue.begin());
                if (entry.id != kHostModule && !_tests.contains(entry.id)) continue;  // unregistered since Begin
                _current = entry;
                _totals = {};
                _turnBegan = a_now;
                ++_modulesRun;
                return entry;
            }
            _running = false;
            _ended = a_now;
            _finished = true;
            return std::nullopt;
        }

        // DHUB-115: the module Next would start now (nothing while a turn is on or the run has no more), and the one
        // whose turn ended last ("" before the first), for the combat wait between turns.
        std::optional<std::string> Upcoming() const
        {
            std::lock_guard lock(_lock);
            if (!_running || _current) return std::nullopt;
            for (const auto& entry : _queue) {
                if (entry.id == kHostModule || _tests.contains(entry.id)) return entry.name;
            }
            return std::nullopt;
        }

        std::string LastTurn() const { std::lock_guard lock(_lock); return _last; }

        Status Report(ModuleId a_module, std::string_view a_json, std::string& a_why, std::vector<Record>& a_out)
        {
            std::lock_guard lock(_lock);
            if (a_module != kHostModule && !_tests.contains(a_module) && !Known(a_module)) return Status::InvalidModule;
            if (!_running || !_current || _current->id != a_module || _closing) return Status::NotReady;
            const auto step = ParseStep(a_json, a_why);
            if (!step) return Status::InvalidArgument;
            AddStep(a_out, *step);
            return Status::Ok;
        }

        Status Finish(ModuleId a_module, std::int64_t a_now, std::vector<Record>& a_out)
        {
            std::lock_guard lock(_lock);
            if (a_module != kHostModule && !_tests.contains(a_module) && !Known(a_module)) return Status::InvalidModule;
            if (!_running || !_current || _current->id != a_module || _closing) return Status::NotReady;
            TurnOver(a_out, a_now);
            return Status::Ok;
        }

        // Called every frame: a turn past the time-out gets one FAIL "timed out" and ends.
        std::vector<Record> Tick(std::int64_t a_now)
        {
            std::lock_guard lock(_lock);
            std::vector<Record> out;
            if (_running && _current && !_closing && a_now - _turnBegan >= _timeoutMs) {
                _timedOut.push_back(_current->name);
                AddStep(out, Step{ "timeout", Outcome::Fail, "timed out: no FinishSelfTest within " + std::to_string(_timeoutMs / 1000) + " s" });
                TurnOver(out, a_now);
            }
            return out;
        }

        // Stops a run now (DovahHub is unloading, or a load threw the game away): the running turn ends as a FAIL.
        std::vector<Record> Abort(std::string_view a_why, std::int64_t a_now)
        {
            std::lock_guard lock(_lock);
            std::vector<Record> out;
            if (!_running) return out;
            if (_current) {
                if (!_closing) AddStep(out, Step{ "aborted", Outcome::Fail, CleanDetail(a_why) });
                EndTurn(out, _closing ? _turnEnded : a_now);
            }
            _queue.clear();
            _running = false;
            _ended = a_now;
            _finished = true;
            return out;
        }

        bool Running() const { std::lock_guard lock(_lock); return _running; }
        std::string RunId() const { std::lock_guard lock(_lock); return _runId; }

        void SetTimeoutMs(std::int64_t a_ms) { std::lock_guard lock(_lock); _timeoutMs = a_ms; }

        // DHUB-114: with the menu check on, a turn that ends (finished, timed out or unregistered) takes no more steps,
        // but its DONE waits until the host has looked for menus it left open: MenuCheckDue, then CloseTurn. Off, the
        // turn ends at once.
        void SetMenuCheck(bool a_on, std::int64_t a_settleMs = kMenuSettleMs)
        {
            std::lock_guard lock(_lock);
            _menuCheck = a_on;
            _settleMs = (std::max<std::int64_t>)(a_settleMs, 0);
        }

        // The module whose ended turn is due its menu check (its settle time is up), else nothing.
        std::optional<std::string> MenuCheckDue(std::int64_t a_now) const
        {
            std::lock_guard lock(_lock);
            if (!_running || !_current || !_closing || a_now < _turnEnded + _settleMs) return std::nullopt;
            return _current->name;
        }

        // The check's answer: one FAIL for each menu the module left open, then its DONE (timed to when the turn
        // ended, not to the check).
        std::vector<Record> CloseTurn(const std::vector<std::string>& a_leftOpen)
        {
            std::lock_guard lock(_lock);
            std::vector<Record> out;
            if (!_running || !_current || !_closing) return out;
            for (const auto& menu : a_leftOpen) {
                AddStep(out, Step{ "menu.left-open", Outcome::Fail,
                                   CleanDetail("module " + _current->name + " left " + menu + " open; DovahHub closed it before the next module") });
            }
            EndTurn(out, _turnEnded);
            return out;
        }

        struct Summary
        {
            std::string runId;
            bool running = false;
            bool finished = false;
            std::string current;
            Totals totals;
            int modules = 0;
            std::int64_t ms = 0;
            std::vector<std::string> without;
            std::vector<std::string> timedOut;
            std::vector<nlohmann::json> rows;
        };

        Summary Summarise(std::int64_t a_now) const
        {
            std::lock_guard lock(_lock);
            Summary out;
            out.runId = _runId;
            out.running = _running;
            out.finished = _finished && !_running;
            out.current = _current ? _current->name : std::string{};
            out.totals = _runTotals;
            out.modules = _modulesRun;
            out.ms = (_running ? a_now : _ended) - _began;
            out.without = _without;
            out.timedOut = _timedOut;
            out.rows = _rows;
            return out;
        }

        // # SELFTEST run 20261112-101500: modules=3 pass=12 fail=1 skip=2 ms=48211; no self-test: chronicle, wheel
        static std::string SummaryLine(const Summary& a_summary)
        {
            std::string line = "SELFTEST RUN " + a_summary.runId + " modules=" + std::to_string(a_summary.modules) +
                               " pass=" + std::to_string(a_summary.totals.pass) + " fail=" + std::to_string(a_summary.totals.fail) +
                               " skip=" + std::to_string(a_summary.totals.skip) + " ms=" + std::to_string((std::max<std::int64_t>)(a_summary.ms, 0));
            std::string without;
            for (const auto& name : a_summary.without) without += (without.empty() ? "" : ",") + name;
            line += " without=" + (without.empty() ? std::string("-") : without);
            return line;
        }

    private:
        // A module that registered a test at some point (it may have been unregistered since): its late calls are
        // NotReady rather than InvalidModule.
        bool Known(ModuleId a_module) const { return _current && _current->id == a_module; }

        void AddStep(std::vector<Record>& a_out, const Step& a_step)
        {
            _totals.Add(a_step.outcome);
            _runTotals.Add(a_step.outcome);
            nlohmann::json row{ { "n", _rows.size() }, { "module", _current->name }, { "step", a_step.step },
                                { "result", Lower(OutcomeName(a_step.outcome)) }, { "detail", a_step.detail } };
            _rows.push_back(row);
            a_out.push_back(Record{ _current->name, StepLine(_current->name, a_step), std::move(row) });
        }

        // A turn is over: at once, or after its menu check.
        void TurnOver(std::vector<Record>& a_out, std::int64_t a_now)
        {
            if (!_menuCheck) {
                EndTurn(a_out, a_now);
                return;
            }
            _closing = true;
            _turnEnded = a_now;
        }

        void EndTurn(std::vector<Record>& a_out, std::int64_t a_now)
        {
            const auto ms = a_now - _turnBegan;
            nlohmann::json row{ { "n", _rows.size() }, { "module", _current->name }, { "done", true }, { "pass", _totals.pass }, { "fail", _totals.fail },
                                { "skip", _totals.skip }, { "ms", (std::max<std::int64_t>)(ms, 0) } };
            _rows.push_back(row);
            a_out.push_back(Record{ _current->name, DoneLine(_current->name, _totals, ms), std::move(row) });
            _last = _current->name;
            _current.reset();
            _closing = false;
        }

        mutable std::mutex _lock;
        std::map<ModuleId, Entry> _tests;
        std::vector<Entry> _queue;
        std::optional<Entry> _current;
        std::string _runId;
        std::string _last;
        std::vector<std::string> _without;
        std::vector<std::string> _timedOut;
        std::vector<nlohmann::json> _rows;
        Totals _totals;
        Totals _runTotals;
        int _modulesRun = 0;
        std::int64_t _began = 0;
        std::int64_t _ended = 0;
        std::int64_t _turnBegan = 0;
        std::int64_t _timeoutMs = kTimeoutMs;
        std::int64_t _turnEnded = 0;
        std::int64_t _settleMs = kMenuSettleMs;
        bool _menuCheck = false;
        bool _closing = false;
        bool _running = false;
        bool _finished = false;
    };
}
