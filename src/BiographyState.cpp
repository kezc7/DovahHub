#ifndef DOVAHHUB_BIOGRAPHY_TEST
#include "pch.h"
#endif
#include "JsonRead.h"
#include "Utf8Cut.h"
#include "BiographyState.h"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace DovahHub::Biography
{
    namespace {
        bool Text(const std::string& value, std::size_t limit) { return value.size() <= limit && value.find('\0') == std::string::npos; }
        bool Valid(const Event& e) {
            return (e.kind == "begin" || CategoryOf(e.kind)) && Text(e.key, 768) && Text(e.subjectId, 320) &&
                Text(e.subject, 192) && Text(e.race, 160) && Text(e.affiliation, 160) && Text(e.detail, 1024) && Text(e.source, 256) &&
                Text(e.questClass, 32) && (e.questClass == "unknown" || e.questClass == "player-facing" || e.questClass == "radiant" ||
                    e.questClass == "background" || e.questClass == "technical") &&
                Text(e.locationId, 320) && Text(e.location, 192) && Text(e.region, 192) && Text(e.date, 128) &&
                std::isfinite(e.days) && e.days >= 0 && e.days <= 1e8 && e.value <= 1000000;
        }
        // DHUB-165: room for a_add more bytes beside a_used, with no unsigned underflow (kMaxBytes-a_used wrapped to a
        // huge number once a_used passed the cap, and then every event fitted and the save was too big to write).
        bool Fits(std::size_t a_used, std::size_t a_add) {
            return a_used <= kMaxBytes && a_add <= kMaxBytes - a_used;
        }
        // DHUB-255: a life fact's text is cut on a whole UTF-8 character. A character cut in two was saved as U+FFFD
        // (three bytes), which took the field past its limit, and the next load refused the whole story.
        std::string Cut(std::string a_text, std::size_t a_max) { Utf8::CutTo(a_text, a_max); return a_text; }
        // A story saved that way loads: a text field over its limit is cut again instead of refusing the record.
        void CutLong(Event& e) {
            Utf8::CutTo(e.subjectId, 320); Utf8::CutTo(e.subject, 192); Utf8::CutTo(e.race, 160); Utf8::CutTo(e.affiliation, 160);
            Utf8::CutTo(e.detail, 1024); Utf8::CutTo(e.source, 256); Utf8::CutTo(e.locationId, 320); Utf8::CutTo(e.location, 192);
            Utf8::CutTo(e.region, 192); Utf8::CutTo(e.date, 128);
        }
        bool Unsigned(const Json& value, std::uint64_t max) {
            return value.is_number_integer() && value.get<double>() >= 0 && value.get<double>() <= static_cast<double>(max);
        }
    }
    unsigned CategoryOf(std::string_view kind) {
        if (kind == "level" || kind == "skill" || kind == "soul") return Progress;
        if (kind == "quest-start" || kind == "quest-complete" || kind == "quest-fail" || kind == "quest-stop" || kind == "quest-stage") return Quests;
        if (kind == "discovery") return Exploration;
        if (kind == "dragon" || kind == "named-death") return Combat;
        if (kind == "marriage" || kind == "adoption" || kind == "home" || kind == "companion" || kind == "milestone") return Life;
        return 0;
    }
    unsigned ModuleCategory(std::string_view kind) {
        if (kind == "joined" || kind == "acquired" || kind == "lost" || kind == "note") return Life;
        if (kind == "built" || kind == "achieved") return Progress;
        if (kind == "found") return Exploration;
        if (kind == "defeated") return Combat;
        return 0;
    }
    std::optional<ModuleMoment> ReadModuleMoment(std::string_view module, std::string_view json, std::string* why) {
        const auto fail = [&](const char* reason) { if (why) *why = reason; return std::optional<ModuleMoment>{}; };
        if (json.size() > kMaxModuleEventBytes) return fail("over 4 KiB");
        const auto data = Json::parse(json, nullptr, false);
        if (!data.is_object()) return fail("not a JSON object");
        const auto text = [&](const char* field, std::size_t max, std::string& out) {
            if (!data.contains(field)) return true;
            if (!data[field].is_string()) return false;
            out = data[field].get<std::string>();
            if (out.size() > max || out.find('\0') != std::string::npos) return false;
            for (auto& c : out) if (static_cast<unsigned char>(c) < 0x20) c = ' ';
            return true;
        };
        ModuleMoment m; m.module = std::string(module);
        std::string key, subject, detail, line;
        if (!text("key", 200, key) || key.find_first_not_of(' ') == std::string::npos) return fail("no key, or a key over 200 chars");
        if (!text("kind", 32, m.kind) || !ModuleCategory(m.kind)) return fail("an unknown kind");
        if (!text("subject", 120, subject) || !text("detail", 240, detail) || !text("text", 240, line)) return fail("subject, detail or text too long, or not text");
        if (m.kind == "note" && line.find_first_not_of(' ') == std::string::npos) return fail("a note needs text");
        if (m.kind != "note" && line.empty() && subject.find_first_not_of(' ') == std::string::npos) return fail("no subject and no text");
        if (data.contains("value")) {
            if (!data["value"].is_number() || data["value"].get<double>() < 0 || data["value"].get<double>() > 1000000) return fail("value outside 0..1000000");
            m.event.value = static_cast<unsigned>(data["value"].get<double>());
        }
        if (data.contains("date")) {
            if (!data["date"].is_number() || !std::isfinite(data["date"].get<double>()) || data["date"].get<double>() < 0 || data["date"].get<double>() > 1e8) return fail("date is not game days passed");
            m.days = data["date"].get<double>();
        }
        if (data.contains("photo") && !data["photo"].is_boolean()) return fail("photo is not true or false");
        m.photo = DovahHub::JsonRead::Value(data, "photo", false);
        m.event.kind = "milestone";
        m.event.key = "module:" + m.module + ":" + key;
        m.event.subject = subject;
        if (!line.empty()) {
            m.event.detail = detail.empty() ? line : line + " " + detail;
            m.event.source = "module:" + m.module + ":" + m.kind + ":line";
        } else {
            m.event.detail = detail;
            m.event.source = "module:" + m.module + ":" + m.kind;
        }
        return m;
    }
    bool IsModuleEvent(const Event& e) { return e.kind == "milestone" && e.source.starts_with("module:"); }
    std::string ModuleIdOf(const Event& e) {
        if (!IsModuleEvent(e)) return {};
        const auto end = e.source.find(':', 7);
        return e.source.substr(7, end == std::string::npos ? std::string::npos : end - 7);
    }
    std::string ModuleKindOf(const Event& e) {
        if (!IsModuleEvent(e)) return {};
        const auto start = e.source.find(':', 7);
        if (start == std::string::npos) return {};
        const auto end = e.source.find(':', start + 1);
        return e.source.substr(start + 1, end == std::string::npos ? std::string::npos : end - start - 1);
    }
    QuestClass ClassifyQuest(const QuestEvidence& evidence) {
        // Only what the player can see in the journal counts: a journal entry or a displayed objective.
        // A quest type alone isn't enough (mods' menu, alias and tracker quests carry one), so anything
        // else is background, or technical when it has no name or is excluded from export.
        if (evidence.journalVisible) return QuestClass::PlayerFacing;
        if (evidence.excludedFromExport || !evidence.hasDisplayName) return QuestClass::Technical;
        return QuestClass::Background;
    }
    std::string QuestClassName(QuestClass classification) {
        switch (classification) {
        case QuestClass::PlayerFacing: return "player-facing";
        case QuestClass::Radiant: return "radiant";
        case QuestClass::Background: return "background";
        case QuestClass::Technical: return "technical";
        default: return "unknown";
        }
    }
    QuestClass QuestClassFromName(std::string_view name) {
        if (name == "player-facing") return QuestClass::PlayerFacing;
        if (name == "radiant") return QuestClass::Radiant;
        if (name == "background") return QuestClass::Background;
        if (name == "technical") return QuestClass::Technical;
        return QuestClass::Unknown;
    }
    bool IsHiddenQuest(QuestClass classification) {
        return classification == QuestClass::Background || classification == QuestClass::Technical;
    }
    std::string NaturalQuestName(std::string_view displayName) {
        std::string out(displayName);
        while (!out.empty() && std::isspace(static_cast<unsigned char>(out.back()))) out.pop_back();
        std::size_t first=0; while (first<out.size() && std::isspace(static_cast<unsigned char>(out[first]))) ++first;
        if (first) out.erase(0,first);
        return out;
    }
    Json EventJson(const Event& e) {
        return {{"id",e.id},{"kind",e.kind},{"key",e.key},{"subjectId",e.subjectId},{"subject",e.subject},
            {"race",e.race},{"affiliation",e.affiliation},{"detail",e.detail},{"source",e.source},{"questClass",e.questClass},{"locationId",e.locationId},
            {"location",e.location},{"region",e.region},{"date",e.date},{"days",e.days},{"value",e.value}};
    }
    Json OptionsJson(const Options& o) {
        return {{"enabled",o.enabled},{"chosen",o.chosen},{"detailed",o.detailed},{"notifications",o.notifications},{"chapters",o.chapters},
            {"dates",o.dates},{"categories",o.categories},{"perspective",o.perspective}};
    }
    bool ReadOptions(const Json& data, Options& out) {
        try {
            if (!data.is_object()) return false;
            for (const auto* field : {"enabled","detailed","notifications","chapters","dates"}) if (!data.at(field).is_boolean()) return false;
            if (!Unsigned(data.at("categories"), All | Life)) return false;
            if (data.contains("chosen") && !data.at("chosen").is_boolean()) return false;
            Options next;
            next.enabled=data.at("enabled"); next.detailed=data.at("detailed"); next.notifications=data.at("notifications");
            next.chapters=data.at("chapters"); next.dates=data.at("dates"); next.categories=data.at("categories").get<unsigned>() & All;
            next.chosen=DovahHub::JsonRead::Value(data, "chosen",false);
            next.perspective=data.at("perspective").get<std::string>();
            if (next.perspective!="first" && next.perspective!="third" && next.perspective!="chronicle") return false;
            out=std::move(next); return true;
        } catch (const std::exception&) { return false; }
    }
    void Store::Index(const Event& e) {
        if (!e.key.empty()) keys.insert(e.key);
        if (!e.subjectId.empty() && e.kind.starts_with("quest-")) {
            if (e.kind == "quest-start") questCycle[e.subjectId]=e.id;
            if (e.kind != "quest-stage") questStatus[e.subjectId]=e.kind;
        }
    }
    bool Store::Record(Event e) {
        if (!options.enabled || (e.kind != "begin" && !((options.categories | Life) & CategoryOf(e.kind))) || !Valid(e)) return false;
        if (e.kind.starts_with("quest-") && !e.subjectId.empty()) {
            if (e.kind != "quest-stage" && questStatus[e.subjectId] == e.kind) return false;
            const auto cycle = e.kind == "quest-start" ? events.size()+1 : questCycle[e.subjectId];
            e.key = e.kind + ":" + e.subjectId + ":" + std::to_string(cycle) + (e.kind == "quest-stage" ? ":"+std::to_string(e.value) : "");
        }
        if (!e.key.empty() && keys.contains(e.key)) return false;
        e.id=events.size()+1;
        const auto bytes=EventJson(e).dump(-1,' ',false,Json::error_handler_t::replace).size()+1;
        if (events.size() >= kMaxEvents || !Fits(encodedBytes, bytes)) {
            if (dropped < UINT32_MAX) ++dropped; ++revision; return false;
        }
        encodedBytes+=bytes; Index(e); events.push_back(std::move(e)); ++revision; return true;
    }
    std::vector<Event> Store::Notice(const std::vector<LifeFact>& facts) {
        std::vector<Event> out;
        if (!options.enabled) return out;
        const bool first=!baselined; baselined=true;
        for (const auto& fact:facts) {
            if (fact.key.empty() || fact.key.size()>320 || !(CategoryOf(fact.kind)&Life) || known.contains(fact.key)) continue;
            if (known.size()>=kMaxKnown || !Fits(encodedBytes, fact.key.size()+4)) break;  // DHUB-165: within the cap
            known.insert(fact.key); encodedBytes+=fact.key.size()+4;
            if (first) continue;  // already true when the story began: remembered, not told
            Event e; e.kind=fact.kind; e.key="life:"+fact.key; e.subject=Cut(fact.subject,192); e.subjectId=Cut(fact.subjectId,320);
            e.detail=Cut(fact.detail,1024); e.value=(std::min)(fact.value,1000000u);
            if (fact.days>=0 && std::isfinite(fact.days)) { e.days=fact.days; e.date=Cut(fact.date,128); e.location=Cut(fact.place,192); }
            out.push_back(std::move(e));
        }
        ++revision; return out;
    }
    std::string Store::Encode() const {
        Json rows=Json::array(); for (const auto& e:events) rows.push_back(EventJson(e));
        Json facts=Json::array(); for (const auto& key:known) facts.push_back(key);
        return Json{{"schema",1},{"options",OptionsJson(options)},{"dropped",dropped},{"events",std::move(rows)},
            {"known",std::move(facts)},{"baselined",baselined}}.dump(-1,' ',false,Json::error_handler_t::replace);
    }
    bool Store::Decode(std::string_view text) {
        if (text.size()>kMaxBytes) return false;
        try {
            const auto data=Json::parse(text); Store next;
            if (data.at("schema") != 1 || !ReadOptions(data.at("options"),next.options) ||
                !data.at("events").is_array() || data.at("events").size()>kMaxEvents || !Unsigned(data.at("dropped"),UINT32_MAX)) return false;
            next.dropped=data.at("dropped");
            // On by default: a story that was never turned on starts recording.
            if (!next.options.chosen && !next.options.enabled) next.options.enabled=true;
            if (data.contains("baselined")) { if (!data.at("baselined").is_boolean()) return false; next.baselined=data.at("baselined"); }
            if (data.contains("known")) {
                const auto& facts=data.at("known");
                if (!facts.is_array() || facts.size()>kMaxKnown) return false;
                for (const auto& key:facts) {
                    if (!key.is_string() || key.get_ref<const std::string&>().empty() || key.get_ref<const std::string&>().size()>320) return false;
                    if (!Fits(next.encodedBytes, key.get_ref<const std::string&>().size()+4)) return false;
                    next.known.insert(key.get<std::string>()); next.encodedBytes+=key.get_ref<const std::string&>().size()+4;
                }
            }
            for (const auto& row:data.at("events")) {
                Event e;
                if (!Unsigned(row.at("id"),kMaxEvents) || !Unsigned(row.at("value"),1000000)) return false;
                e.id=row.at("id"); e.value=row.at("value");
                e.kind=row.at("kind"); e.key=row.at("key"); e.subjectId=row.at("subjectId"); e.subject=row.at("subject");
                e.race=row.at("race"); e.affiliation=row.at("affiliation"); e.detail=row.at("detail"); e.source=DovahHub::JsonRead::Value(row, "source",std::string{});
                e.questClass=DovahHub::JsonRead::Value(row, "questClass",std::string{"unknown"});
                e.locationId=row.at("locationId"); e.location=row.at("location"); e.region=row.at("region"); e.date=row.at("date");
                if (!row.at("days").is_number()) return false; e.days=row.at("days");
                CutLong(e);
                if (e.id!=next.events.size()+1 || !Valid(e) || (!e.key.empty() && next.keys.contains(e.key))) return false;
                const auto bytes=EventJson(e).dump(-1,' ',false,Json::error_handler_t::replace).size()+1;
                if(!Fits(next.encodedBytes, bytes)) return false;
                next.encodedBytes+=bytes; next.Index(e); next.events.push_back(std::move(e));
            }
            next.revision=revision+1; next.generation=generation+1; *this=std::move(next); return true;
        } catch (const std::exception&) { return false; }
    }
    void Store::Clear() { const auto next=revision+1, boundary=generation+1; *this=Store{}; revision=next; generation=boundary; }
}
