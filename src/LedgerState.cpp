#ifndef DOVAHHUB_LEDGER_TEST
#include "pch.h"
#endif
#include "JsonRead.h"
#include "Utf8Cut.h"
#include "LedgerState.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace DovahHub::Ledger
{
    using Json = nlohmann::json;

    namespace
    {
        constexpr std::int64_t kPurchaseRecordFloor = 1000;  // smaller purchases never make a story moment

        bool Spending(const Entry& a_entry)
        {
            return a_entry.amount < 0 && a_entry.category != "stashed";
        }

        void Milestones(State& a_state, const Entry& a_entry, std::vector<Moment>& a_out)
        {
            if (!a_state.records.passed10k && a_entry.balance >= 10000) {
                a_state.records.passed10k = true;
                a_out.push_back({ "achieved", "ledger:gold:10000", "10,000 gold", 10000 });
            }
            if (!a_state.records.passed100k && a_entry.balance >= 100000) {
                a_state.records.passed100k = true;
                a_out.push_back({ "achieved", "ledger:gold:100000", "100,000 gold", 100000 });
            }
        }

        void Purchase(State& a_state, const Entry& a_entry, std::vector<Moment>& a_out)
        {
            const bool purchase = (a_entry.category == "trade" && a_entry.bought > 0) || (!a_entry.module.empty() && a_entry.amount < 0);
            if (!purchase || a_entry.amount >= 0) return;
            const auto spent = -a_entry.amount;
            if (spent < kPurchaseRecordFloor || spent <= a_state.records.biggestPurchase) return;
            a_state.records.biggestPurchase = spent;
            a_state.records.biggestPurchaseName = a_entry.note;
            a_out.push_back({ "acquired", "ledger-purchase-" + std::to_string(a_entry.id), a_entry.note, spent });  // the value carries the gold
        }

        Json EntryJson(const Entry& a_e)
        {
            Json out = { { "id", a_e.id }, { "days", a_e.days }, { "amount", a_e.amount }, { "balance", a_e.balance }, { "category", a_e.category },
                         { "note", a_e.note }, { "place", a_e.place }, { "who", a_e.who }, { "session", a_e.session } };
            if (a_e.sold || a_e.bought) {
                out["sold"] = a_e.sold;
                out["bought"] = a_e.bought;
            }
            if (!a_e.bestName.empty()) {
                out["bestName"] = a_e.bestName;
                out["bestValue"] = a_e.bestValue;
            }
            if (!a_e.module.empty()) out["module"] = a_e.module;
            if (a_e.open) out["open"] = true;
            return out;
        }

        std::int64_t Int(const Json& a_json, const char* a_key)
        {
            const auto& n = a_json.at(a_key);
            if (!n.is_number_integer()) throw std::runtime_error("not an integer");
            return n.get<std::int64_t>();
        }

        double Days(const Json& a_json, const char* a_key)
        {
            const auto value = a_json.at(a_key).get<double>();
            if (!std::isfinite(value) || value < 0 || value > 1e8) throw std::runtime_error("bad days");
            return value;
        }

        // DHUB-256: ledger text is cut on a whole UTF-8 character. A character cut in two is saved as U+FFFD.
        std::string Cut(const std::string& a_text, std::size_t a_max)
        {
            std::string text = a_text.size() > a_max ? a_text.substr(0, a_max + 3) : a_text;
            DovahHub::Utf8::CutTo(text, a_max);
            return text;
        }

        std::string Text(const Json& a_json, const char* a_key, std::size_t a_max)
        {
            return Cut(a_json.value(a_key, std::string()), a_max);
        }
    }

    std::string Classify(std::uint32_t a_flags, std::int64_t a_amount)
    {
        if ((a_flags & kBounty) && a_amount < 0) return "fines";
        if (a_flags & kBarter) return "trade";
        if ((a_flags & kTraining) && a_amount < 0) return "training";
        if (a_flags & kContainer) return a_amount > 0 ? "loot" : "stashed";
        if ((a_flags & kWorld) && a_amount > 0) return "found";
        if (a_flags & (kQuest | kDialogue)) return a_amount > 0 ? "reward" : "payment";
        return "other";
    }

    std::vector<Moment> CloseOpen(State& a_state)
    {
        std::vector<Moment> moments;
        if (!a_state.entries.empty() && a_state.entries.back().open) {
            auto& entry = a_state.entries.back();
            entry.open = false;
            if (entry.bought && entry.amount < 0 && entry.note.empty()) entry.note = entry.who;
            Purchase(a_state, entry, moments);
        }
        return moments;
    }

    std::vector<Moment> Add(State& a_state, const Change& a_change)
    {
        std::vector<Moment> moments;
        if (!a_state.settings.enabled || a_change.amount == 0) return moments;
        const auto category = Classify(a_change.flags, a_change.amount);
        auto* open = !a_state.entries.empty() && a_state.entries.back().open ? &a_state.entries.back() : nullptr;
        const bool continues = open && category == "trade" && open->who == a_change.who && a_change.days - open->days <= kBarterGapDays && a_change.days >= open->days;
        if (open && !continues) {
            auto closed = CloseOpen(a_state);
            moments.insert(moments.end(), closed.begin(), closed.end());
            open = nullptr;
        }
        Entry* entry = continues ? open : nullptr;
        if (!entry) {
            Entry fresh;
            fresh.id = a_state.nextId++;
            fresh.days = a_change.days;
            fresh.category = category;
            fresh.place = Cut(a_change.place, 120);
            fresh.who = Cut(a_change.who, 120);
            fresh.session = a_state.session;
            fresh.open = category == "trade";
            a_state.entries.push_back(std::move(fresh));
            entry = &a_state.entries.back();
        }
        entry->days = (std::max)(entry->days, a_change.days);
        entry->amount += a_change.amount;
        entry->balance = a_change.balance;
        for (const auto& item : a_change.items) {
            if (item.toPlayer) {
                entry->bought += static_cast<std::uint32_t>((std::max)(1, item.count));
                if (item.value > entry->boughtBestValue) {
                    entry->boughtBestValue = item.value;
                    if (category == "trade") entry->note = Cut(item.name, 120);  // the dearest thing bought names a purchase
                }
            } else {
                entry->sold += static_cast<std::uint32_t>((std::max)(1, item.count));
                if (item.value > entry->bestValue) {
                    entry->bestValue = item.value;
                    entry->bestName = Cut(item.name, 120);
                }
            }
        }
        Milestones(a_state, *entry, moments);
        if (!entry->open) Purchase(a_state, *entry, moments);
        if (a_state.entries.size() > kMaxEntries) RollUp(a_state, a_change.days);
        return moments;
    }

    void RollUp(State& a_state, double a_nowDays)
    {
        const bool limited = a_state.settings.keepDays > 0;
        const double cutoff = a_nowDays - static_cast<double>(a_state.settings.keepDays);
        std::size_t keepFrom = 0;
        while (keepFrom < a_state.entries.size()) {
            const auto& entry = a_state.entries[keepFrom];
            const bool old = limited && entry.days < cutoff;
            const bool over = a_state.entries.size() - keepFrom > kMaxEntries;
            if ((!old && !over) || entry.open) break;
            const auto day = static_cast<std::int64_t>(std::floor(entry.days));
            if (a_state.daily.empty() || a_state.daily.back().day != day) {
                if (!a_state.daily.empty() && a_state.daily.back().day > day) {
                    // out of order (a clock wound back): fold into the last day kept
                } else {
                    a_state.daily.push_back({ day });
                }
            }
            auto& daily = a_state.daily.back();
            if (entry.amount > 0) daily.income[entry.category] += entry.amount;
            else daily.spending[entry.category] += -entry.amount;
            daily.balance = entry.balance;
            ++daily.count;
            ++keepFrom;
        }
        if (keepFrom) a_state.entries.erase(a_state.entries.begin(), a_state.entries.begin() + static_cast<std::ptrdiff_t>(keepFrom));
        if (a_state.daily.size() > kMaxDaily) a_state.daily.erase(a_state.daily.begin(), a_state.daily.begin() + static_cast<std::ptrdiff_t>(a_state.daily.size() - kMaxDaily));
    }

    bool Label(State& a_state, const std::string& a_module, const std::string& a_category, const std::string& a_note, const std::string& a_key,
               std::int64_t a_amount, double a_nowDays)
    {
        constexpr double kMoment = 1.0 / 24.0 / 60.0 * 2.0;  // two game minutes
        for (auto it = a_state.entries.rbegin(); it != a_state.entries.rend() && it - a_state.entries.rbegin() < 4; ++it) {
            if (!it->module.empty() || a_nowDays - it->days > kMoment || it->days - a_nowDays > kMoment) continue;
            if (a_amount != 0 && it->amount != a_amount) continue;
            it->module = Cut(a_module, 32);
            it->category = Cut(a_category, 32);
            if (!a_note.empty()) it->note = Cut(a_note, 120);
            it->open = false;
            return true;
        }
        if (a_state.notes.size() >= kMaxNotes) a_state.notes.erase(a_state.notes.begin());
        a_state.notes.push_back({ a_nowDays, Cut(a_module, 32), Cut(a_category, 32), Cut(a_note, 120), Cut(a_key, 120), a_amount });
        return false;
    }

    Json Query(const State& a_state, std::string_view a_range, std::string_view a_category, double a_nowDays, std::size_t a_limit, std::size_t a_offset)
    {
        const bool session = a_range == "session", week = a_range == "week";
        const double since = week ? a_nowDays - 7.0 : -1.0;
        const auto inRange = [&](const Entry& e) { return session ? e.session == a_state.session : e.days >= since; };
        Json rows = Json::array();
        Json totals = Json::object();
        Json counts = Json::object();
        std::map<std::int64_t, std::int64_t> balance;  // day -> balance at its end
        std::size_t matched = 0, all = 0;
        const auto count = [&](const std::string& a_cat, std::int64_t a_amount) {
            auto& row = totals[a_cat];
            if (!row.is_object()) row = { { "income", 0 }, { "spending", 0 } };
            if (a_amount > 0) row["income"] = row["income"].get<std::int64_t>() + a_amount;
            else row["spending"] = row["spending"].get<std::int64_t>() - a_amount;
        };
        if (!session) {
            for (const auto& d : a_state.daily) {
                if (static_cast<double>(d.day) + 1.0 < since) continue;
                for (const auto& [cat, value] : d.income) count(cat, value);
                for (const auto& [cat, value] : d.spending) count(cat, -value);
                balance[d.day] = d.balance;
            }
        }
        // Newest first for the list; the totals and the chart take every entry in range.
        for (const auto& e : a_state.entries) {
            if (!inRange(e)) continue;
            ++all;
            count(e.category, e.amount);
            counts[e.category] = counts.value(e.category, 0) + 1;
            balance[static_cast<std::int64_t>(std::floor(e.days))] = e.balance;
        }
        for (auto it = a_state.entries.rbegin(); it != a_state.entries.rend(); ++it) {
            if (!inRange(*it) || (!a_category.empty() && a_category != "all" && it->category != a_category)) continue;
            if (matched++ < a_offset || rows.size() >= a_limit) continue;
            rows.push_back(EntryJson(*it));
        }
        Json series = Json::array();
        std::int64_t top = 0;
        for (const auto& [day, value] : balance) {
            series.push_back({ day, value });
            top = (std::max)(top, value);
        }
        // Marks at large entries: at least 500 gold and a tenth of the range's top balance.
        Json marks = Json::array();
        const auto threshold = (std::max<std::int64_t>)(500, top / 10);
        for (const auto& e : a_state.entries) {
            if (inRange(e) && (e.amount >= threshold || -e.amount >= threshold)) {
                marks.push_back({ { "days", e.days }, { "amount", e.amount }, { "balance", e.balance }, { "note", e.note.empty() ? e.who : e.note }, { "category", e.category } });
            }
        }
        if (marks.size() > 12) marks.erase(marks.begin(), marks.begin() + static_cast<std::ptrdiff_t>(marks.size() - 12));
        std::int64_t earned = 0, spent = 0, bestValue = 0;
        std::string bestName;
        for (const auto& e : a_state.entries) {
            if (e.session != a_state.session) continue;
            if (e.amount > 0 && e.category != "stashed") earned += e.amount;
            if (Spending(e)) spent += -e.amount;
            if (e.bestValue > bestValue) {
                bestValue = e.bestValue;
                bestName = e.bestName;
            }
        }
        Json notes = Json::array();
        for (const auto& n : a_state.notes) {
            notes.push_back({ { "days", n.days }, { "module", n.module }, { "category", n.category }, { "note", n.note }, { "key", n.key }, { "amount", n.amount } });
        }
        // DHUB-107: the best hauls, at most five.
        std::vector<const Run*> best;
        for (const auto& run : a_state.runs) {
            if (run.Haul() > 0) best.push_back(&run);
        }
        std::sort(best.begin(), best.end(), [](const Run* a, const Run* b) { return a->Haul() > b->Haul(); });
        Json hauls = Json::array();
        for (std::size_t i = 0; i < best.size() && i < 5; ++i) {
            hauls.push_back({ { "place", best[i]->place }, { "haul", best[i]->Haul() }, { "days", best[i]->end }, { "cleared", best[i]->cleared },
                              { "found", best[i]->goldOut - best[i]->goldIn }, { "carried", best[i]->valueOut - best[i]->valueIn }, { "bought", best[i]->boughtBefore } });
        }
        return { { "hauls", std::move(hauls) }, { "inRun", a_state.inRun ? Json(a_state.open.place) : Json(nullptr) }, { "range", std::string(a_range) }, { "category", a_category.empty() ? "all" : std::string(a_category) }, { "rows", std::move(rows) },
                 { "matched", matched }, { "inRange", all }, { "totals", std::move(totals) }, { "counts", std::move(counts) }, { "balance", std::move(series) },
                 { "marks", std::move(marks) }, { "session", { { "earned", earned }, { "spent", spent }, { "bestName", bestName }, { "bestValue", bestValue } } },
                 { "notes", std::move(notes) },
                 { "settings", { { "enabled", a_state.settings.enabled }, { "keepDays", a_state.settings.keepDays } } },
                 { "records", { { "biggestPurchase", a_state.records.biggestPurchase }, { "biggestPurchaseName", a_state.records.biggestPurchaseName } } } };
    }

    std::int64_t SpentTradingBefore(const State& a_state, double a_days)
    {
        std::int64_t spent = 0;
        for (const auto& e : a_state.entries) {
            if (e.category == "trade" && e.amount < 0 && e.days <= a_days && a_days - e.days <= kBoughtBeforeDays) spent += -e.amount;
        }
        return spent;
    }

    void BeginRun(State& a_state, const std::string& a_place, double a_days, std::int64_t a_gold, std::int64_t a_value)
    {
        if (a_state.inRun) return;  // still in: the same run, whatever cell
        a_state.inRun = true;
        a_state.open = {};
        a_state.open.place = Cut(a_place, 120);
        a_state.open.start = a_days;
        a_state.open.goldIn = a_gold;
        a_state.open.valueIn = a_value;
        a_state.open.boughtBefore = SpentTradingBefore(a_state, a_days);
    }

    bool EndRun(State& a_state, double a_days, std::int64_t a_gold, std::int64_t a_value, bool a_cleared)
    {
        if (!a_state.inRun) return false;
        a_state.inRun = false;
        auto run = a_state.open;
        run.end = a_days;
        run.goldOut = a_gold;
        run.valueOut = a_value;
        run.cleared = a_cleared;
        constexpr double kMinute = 1.0 / 24.0 / 60.0;
        if (run.end - run.start < kMinute || (run.goldOut == run.goldIn && run.valueOut == run.valueIn)) return false;
        a_state.runs.push_back(std::move(run));
        if (a_state.runs.size() > kMaxRuns) a_state.runs.erase(a_state.runs.begin());
        return true;
    }

    std::string Encode(const State& a_state)
    {
        Json entries = Json::array();
        for (const auto& e : a_state.entries) entries.push_back(EntryJson(e));
        Json daily = Json::array();
        for (const auto& d : a_state.daily) daily.push_back({ { "day", d.day }, { "income", d.income }, { "spending", d.spending }, { "balance", d.balance }, { "count", d.count } });
        Json notes = Json::array();
        for (const auto& n : a_state.notes) notes.push_back({ { "days", n.days }, { "module", n.module }, { "category", n.category }, { "note", n.note }, { "key", n.key }, { "amount", n.amount } });
        Json runs = Json::array();
        for (const auto& r : a_state.runs) {
            runs.push_back({ { "place", r.place }, { "start", r.start }, { "end", r.end }, { "goldIn", r.goldIn }, { "goldOut", r.goldOut }, { "valueIn", r.valueIn },
                             { "valueOut", r.valueOut }, { "bought", r.boughtBefore }, { "cleared", r.cleared } });
        }
        // DHUB-111: the run under way, so a save and load inside the dungeon carries on with it.
        Json openRun = nullptr;
        if (a_state.inRun) {
            openRun = { { "place", a_state.open.place }, { "start", a_state.open.start }, { "goldIn", a_state.open.goldIn }, { "valueIn", a_state.open.valueIn },
                        { "bought", a_state.open.boughtBefore }, { "location", a_state.open.locationKey } };
        }
        const Json out = { { "runs", std::move(runs) }, { "openRun", std::move(openRun) }, { "nextId", a_state.nextId }, { "session", a_state.session }, { "entries", std::move(entries) }, { "daily", std::move(daily) },
                           { "notes", std::move(notes) }, { "settings", { { "enabled", a_state.settings.enabled }, { "keepDays", a_state.settings.keepDays } } },
                           { "records", { { "passed10k", a_state.records.passed10k }, { "passed100k", a_state.records.passed100k },
                                          { "biggestPurchase", a_state.records.biggestPurchase }, { "biggestPurchaseName", a_state.records.biggestPurchaseName } } } };
        return out.dump(-1, ' ', false, Json::error_handler_t::replace);
    }

    bool Decode(std::string_view a_text, State& a_state)
    {
        try {
            const auto json = Json::parse(a_text);
            if (!json.is_object() || !json.at("entries").is_array() || json.at("entries").size() > kMaxEntries || !json.at("daily").is_array() ||
                json.at("daily").size() > kMaxDaily) {
                return false;
            }
            State loaded;
            loaded.nextId = json.at("nextId").get<std::uint64_t>();
            loaded.session = DovahHub::JsonRead::Value(json, "session", 0u);
            std::set<std::uint64_t> ids;
            for (const auto& row : json.at("entries")) {
                Entry e;
                e.id = row.at("id").get<std::uint64_t>();
                if (!e.id || e.id >= loaded.nextId || !ids.insert(e.id).second) return false;
                e.days = Days(row, "days");
                e.amount = Int(row, "amount");
                e.balance = Int(row, "balance");
                e.category = Text(row, "category", 32);
                if (e.category.empty()) return false;
                e.note = Text(row, "note", 120);
                e.place = Text(row, "place", 120);
                e.who = Text(row, "who", 120);
                e.sold = DovahHub::JsonRead::Value(row, "sold", 0u);
                e.bought = DovahHub::JsonRead::Value(row, "bought", 0u);
                e.bestName = Text(row, "bestName", 120);
                e.bestValue = DovahHub::JsonRead::Value(row, "bestValue", static_cast<std::int64_t>(0));
                e.session = DovahHub::JsonRead::Value(row, "session", 0u);
                e.module = Text(row, "module", 32);
                e.open = false;  // a barter can't span a save and a load
                loaded.entries.push_back(std::move(e));
            }
            for (const auto& row : json.at("daily")) {
                Daily d;
                d.day = Int(row, "day");
                for (const auto& [cat, value] : row.at("income").items()) d.income[Cut(cat, 32)] = value.get<std::int64_t>();
                for (const auto& [cat, value] : row.at("spending").items()) d.spending[Cut(cat, 32)] = value.get<std::int64_t>();
                d.balance = Int(row, "balance");
                d.count = DovahHub::JsonRead::Value(row, "count", 0u);
                loaded.daily.push_back(std::move(d));
            }
            if (json.contains("notes")) {
                for (const auto& row : json.at("notes")) {
                    if (loaded.notes.size() >= kMaxNotes) break;
                    loaded.notes.push_back({ Days(row, "days"), Text(row, "module", 32), Text(row, "category", 32), Text(row, "note", 120), Text(row, "key", 120), Int(row, "amount") });
                }
            }
            for (const auto& row : DovahHub::JsonRead::Value(json, "runs", Json::array())) {
                if (loaded.runs.size() >= kMaxRuns) break;
                Run r;
                r.place = Text(row, "place", 120);
                r.start = Days(row, "start");
                r.end = Days(row, "end");
                r.goldIn = Int(row, "goldIn");
                r.goldOut = Int(row, "goldOut");
                r.valueIn = Int(row, "valueIn");
                r.valueOut = Int(row, "valueOut");
                r.boughtBefore = Int(row, "bought");
                r.cleared = DovahHub::JsonRead::Value(row, "cleared", false);
                loaded.runs.push_back(std::move(r));
            }
            // DHUB-111: a run under way when the game was saved. A record from before has none: no run is open.
            if (const auto it = json.find("openRun"); it != json.end() && it->is_object()) {
                loaded.inRun = true;
                loaded.open.place = Text(*it, "place", 120);
                loaded.open.start = Days(*it, "start");
                loaded.open.goldIn = Int(*it, "goldIn");
                loaded.open.valueIn = Int(*it, "valueIn");
                loaded.open.boughtBefore = Int(*it, "bought");
                loaded.open.locationKey = Text(*it, "location", 120);
            }
            const auto& settings = json.at("settings");
            loaded.settings.enabled = DovahHub::JsonRead::Value(settings, "enabled", true);
            loaded.settings.keepDays = (std::min)(DovahHub::JsonRead::Value(settings, "keepDays", 90u), 100000u);
            const auto& records = json.at("records");
            loaded.records.passed10k = DovahHub::JsonRead::Value(records, "passed10k", false);
            loaded.records.passed100k = DovahHub::JsonRead::Value(records, "passed100k", false);
            loaded.records.biggestPurchase = DovahHub::JsonRead::Value(records, "biggestPurchase", static_cast<std::int64_t>(0));
            loaded.records.biggestPurchaseName = Text(records, "biggestPurchaseName", 120);
            a_state = std::move(loaded);
            return true;
        } catch (const std::exception&) {
            return false;
        }
    }
}
