#ifndef DOVAHHUB_BIOGRAPHY_TEST
#include "pch.h"
#endif
#include "BiographyState.h"
#include "UiText.h"
#include <array>

namespace DovahHub::Biography
{
    namespace {
        std::string Quote(const std::string& name) { return "\""+name+"\""; }
        std::string QuestLabel(const Event& event) {
            const auto name=NaturalQuestName(event.subject);
            return name.empty() ? "a quest" : Quote(name);
        }
        std::string HiddenQuestText(const Event& event) {
            if (event.kind=="quest-start") return "A passing encounter began.";
            if (event.kind=="quest-complete") return "A passing encounter ended.";
            if (event.kind=="quest-fail") return "A passing encounter was not completed.";
            if (event.kind=="quest-stop") return "A passing encounter came to an end.";
            return "A passing encounter changed.";
        }
        std::string MarkdownText(std::string_view text) {
            std::string out;
            for (const char c:text) {
                if (c=='\r' || c=='\n') { out+=' '; continue; }
                if (std::string_view("\\`*_{}[]<>#!|").find(c)!=std::string_view::npos) out+='\\';
                out+=c;
            }
            return out;
        }
    }
    namespace {
        // Another mod's moment: its own line, or a sentence for its kind with the detail after it.
        // For each kind: the sentence about me, about me with the detail, about someone, about someone
        // with the detail.
        constexpr std::array<std::array<std::string_view, 5>, 6> kModuleSentences{ {
            { "acquired", "I came by {0}.", "I came by {0}, {1}.", "{0} came by {1}.", "{0} came by {1}, {2}." },
            { "lost", "I lost {0}.", "I lost {0}, {1}.", "{0} lost {1}.", "{0} lost {1}, {2}." },
            { "built", "I built {0}.", "I built {0}, {1}.", "{0} built {1}.", "{0} built {1}, {2}." },
            { "achieved", "I achieved {0}.", "I achieved {0}, {1}.", "{0} achieved {1}.", "{0} achieved {1}, {2}." },
            { "found", "I found {0}.", "I found {0}, {1}.", "{0} found {1}.", "{0} found {1}, {2}." },
            { "defeated", "I defeated {0}.", "I defeated {0}, {1}.", "{0} defeated {1}.", "{0} defeated {1}, {2}." },
        } };
        std::string NarrateModule(const Event& e, const std::string& who, std::string_view perspective) {
            if (e.source.ends_with(":line")) return e.detail;
            const auto kind=ModuleKindOf(e);
            const bool first=perspective=="first", detail=!e.detail.empty();
            if (kind=="joined") {
                if (first) return detail ? Ui("{0} joined me, {1}.",e.subject,e.detail) : Ui("{0} joined me.",e.subject);
                return detail ? Ui("{0} joined {1}, {2}.",e.subject,who,e.detail) : Ui("{0} joined {1}.",e.subject,who);
            }
            for (const auto& v:kModuleSentences) {
                if (kind!=v[0]) continue;
                if (first) return detail ? Ui(v[2],e.subject,e.detail) : Ui(v[1],e.subject);
                return detail ? Ui(v[4],who,e.subject,e.detail) : Ui(v[3],who,e.subject);
            }
            return e.detail;
        }
    }
    std::string Narrate(const Event& e, std::string_view perspective, std::string_view name) {
        const bool first=perspective=="first", chronicle=perspective=="chronicle";
        const std::string who=first ? "I" : name.empty() ? "The Dragonborn" : std::string(name);
        if (IsModuleEvent(e)) return NarrateModule(e,who,perspective);
        const auto questClass=QuestClassFromName(e.questClass);
        if (e.kind.starts_with("quest-") && IsHiddenQuest(questClass)) return HiddenQuestText(e);
        const auto value=std::to_string(e.value);
        const auto& subject=e.subject;
        if (e.kind=="begin") {
            if (first) return e.race.empty() ? Ui("My record begins here as {0}, at level {1}. Earlier adventures are not reconstructed.",subject,value)
                : Ui("My record begins here as {0}, a {1}, at level {2}. Earlier adventures are not reconstructed.",subject,e.race,value);
            if (chronicle) return e.race.empty() ? Ui("The record opens with {0}, at level {1}. Earlier adventures are not reconstructed.",subject,value)
                : Ui("The record opens with {0}, a {1}, at level {2}. Earlier adventures are not reconstructed.",subject,e.race,value);
            return e.race.empty() ? Ui("The record begins with {0}, at level {1}. Earlier adventures are not reconstructed.",subject,value)
                : Ui("The record begins with {0}, a {1}, at level {2}. Earlier adventures are not reconstructed.",subject,e.race,value);
        }
        const auto quest=QuestLabel(e);
        if (e.kind=="quest-start") return chronicle ? Ui("The journey began with {0}.",quest) : first ? Ui("I began {0}.",quest) : Ui("{0} began {1}.",who,quest);
        if (e.kind=="quest-complete") return chronicle ? Ui("The journey reached the end of {0}.",quest) : first ? Ui("I completed {0}.",quest) : Ui("{0} completed {1}.",who,quest);
        if (e.kind=="quest-fail") return Ui("The quest {0} ended in failure.",quest);
        if (e.kind=="quest-stop") return Ui("The path of {0} came to an end.",quest);
        if (e.kind=="quest-stage") return e.detail.empty() ? Ui("The journal for {0} moved on.",quest) : Ui("The journal for {0} moved on — {1}.",quest,e.detail);
        if (e.kind=="level") return first ? Ui("I reached level {0}.",value) : Ui("{0} reached level {1}.",who,value);
        if (e.kind=="skill") return first ? Ui("I reached {0} in {1}.",value,subject) : Ui("{0} reached {1} in {2}.",who,value,subject);
        if (e.kind=="discovery") return first ? Ui("I discovered {0}.",subject) : Ui("{0} discovered {1}.",who,subject);
        if (e.kind=="soul") return first ? Ui("I claimed another dragon soul.") : chronicle ? Ui("Another dragon soul was claimed.") : Ui("{0} claimed another dragon soul.",who);
        if (e.kind=="dragon" || e.kind=="named-death") return first ? Ui("I killed {0}.",subject) : Ui("{0} killed {1}.",who,subject);
        // Life events, read from Family, Homes, Together and Milestones.
        if (e.kind=="marriage") return first ? Ui("I married {0}.",subject) : Ui("{0} married {1}.",who,subject);
        if (e.kind=="adoption") {
            if (e.detail=="adopted") return first ? Ui("I adopted {0}.",subject) : Ui("{0} adopted {1}.",who,subject);
            return first ? Ui("I welcomed {0} into the family.",subject) : Ui("{0} welcomed {1} into the family.",who,subject);
        }
        // "The Dragonborn" after a preposition has its own sentence, so a language can decline it ("mit dem Drachenblut").
        if (e.kind=="home") return first ? Ui("{0} became my home.",subject) : name.empty() ? Ui("{0} became the Dragonborn's home.",subject) : Ui("{0} became {1}'s home.",subject,who);
        if (e.kind=="companion") return first ? Ui("{0} began travelling with me.",subject) : name.empty() ? Ui("{0} began travelling with the Dragonborn.",subject) : Ui("{0} began travelling with {1}.",subject,who);
        if (e.kind=="milestone") {
            if (e.detail.empty()) return first ? Ui("I earned {0}.",subject) : Ui("{0} earned {1}.",who,subject);
            return first ? Ui("I earned {0}, with {1} {2}.",subject,value,e.detail) : Ui("{0} earned {1}, with {2} {3}.",who,subject,value,e.detail);
        }
        return {};
    }
    std::string NarrateTravel(const std::vector<std::string>& places, std::string_view where, std::string_view perspective, std::string_view name) {
        const bool first=perspective=="first";
        const std::string who=first ? "I" : name.empty() ? "The Dragonborn" : std::string(name);
        // "A", "A and B", "A, B and C", then "A, B, C and 2 more places".
        std::string list;
        if (places.size()==1) list=places[0];
        else if (places.size()==2) list=Ui("{0} and {1}",places[0],places[1]);
        else if (places.size()==3) list=Ui("{0} and {1}",places[0]+", "+places[1],places[2]);
        else if (places.size()>3) {
            const auto more=places.size()-3;
            list=Ui(more==1 ? "{0} and {1} more place" : "{0} and {1} more places",places[0]+", "+places[1]+", "+places[2],std::to_string(more));
        }
        if (perspective=="chronicle") return where.empty() ? Ui("The road led on through {0}.",list) : Ui("The road crossed {0}, reaching {1}.",where,list);
        if (first) return where.empty() ? Ui("I travelled on, discovering {0}.",list) : Ui("I explored {0}, discovering {1}.",where,list);
        return where.empty() ? Ui("{0} travelled on, discovering {1}.",who,list) : Ui("{0} explored {1}, discovering {2}.",who,where,list);
    }
    int Rank(const Event& e) {
        if (e.kind.starts_with("quest-") && IsHiddenQuest(QuestClassFromName(e.questClass))) return 0;
        if (IsModuleEvent(e)) {
            const auto kind=ModuleKindOf(e);
            return kind=="joined" || kind=="lost" ? 50 : kind=="acquired" || kind=="achieved" || kind=="defeated" ? 40 : kind=="built" ? 30 : kind=="found" ? 12 : 25;
        }
        if (e.kind=="dragon") return 90;
        if (e.kind=="marriage") return 85;
        if (e.kind=="adoption") return 80;
        if (e.kind=="quest-complete") return 70;
        if (e.kind=="home") return 65;
        if (e.kind=="named-death") return 60;
        if (e.kind=="companion") return 55;
        if (e.kind=="skill") return e.value>=100 ? 45 : 20;
        if (e.kind=="milestone") return 40;
        if (e.kind=="quest-start") return 35;
        if (e.kind=="level") return 15;
        if (e.kind=="discovery") return 10;
        return 0;
    }
    std::string Title(const Event& e) {
        if (e.kind.starts_with("quest-") && IsHiddenQuest(QuestClassFromName(e.questClass))) return {};
        if (IsModuleEvent(e)) {
            const auto kind=ModuleKindOf(e);
            if (e.subject.empty() || kind=="note") return {};
            if (kind=="joined") return Ui("{0} Joins the Road",e.subject);
            if (kind=="lost") return Ui("Farewell, {0}",e.subject);
            if (kind=="defeated") return Ui("The Fall of {0}",e.subject);
            if (kind=="found") return Ui("Finding {0}",e.subject);
            return e.subject;
        }
        if (e.kind=="dragon") {
            if (e.subject.find("Dragon")==std::string::npos) return Ui("The Fall of {0}",e.subject);
            return e.location.empty() ? Ui("The Dragon in the Wilds") : Ui("The Dragon at {0}",e.location);
        }
        if (e.kind=="marriage") return Ui("Wed to {0}",e.subject);
        if (e.kind=="adoption") return Ui("{0} Comes Home",e.subject);
        if (e.kind=="quest-complete") return NaturalQuestName(e.subject).empty() ? "A Quest Remembered" : NaturalQuestName(e.subject);
        if (e.kind=="home") return Ui("A Home in {0}",e.subject);
        if (e.kind=="named-death") return Ui("The Death of {0}",e.subject);
        if (e.kind=="companion") return Ui("{0} Joins the Road",e.subject);
        if (e.kind=="skill") return Ui(e.value>=100 ? "Master of {0}" : "Growing in {0}",e.subject);
        if (e.kind=="milestone") return e.subject;
        if (e.kind=="quest-start") return NaturalQuestName(e.subject).empty() ? "A New Quest" : NaturalQuestName(e.subject);
        if (e.kind=="level") return Ui("Level {0}",std::to_string(e.value));
        if (e.kind=="discovery") return Ui("Into {0}",e.subject);
        return {};
    }
    void Book::Clear() {
        chapters=Json::array(); entries=Json::array(); people=Json::array(); places=Json::array(); counts=Json::object();
        personIndex.clear(); placeIndex.clear(); processed=0; perspective.clear(); character.clear(); generation=UINT64_MAX;
    }
    void Book::Sync(const Store& store, std::string_view name) {
        if (generation!=store.generation || processed>store.events.size() || perspective!=store.options.perspective || automatic!=store.options.chapters || character!=name) {
            Clear(); perspective=store.options.perspective; automatic=store.options.chapters; character=name;
            generation=store.generation;
        }
        while (processed<store.events.size()) {
            const auto& e=store.events[processed];
            const bool backgroundQuest=e.kind.starts_with("quest-") && IsHiddenQuest(QuestClassFromName(e.questClass));
            auto row=EventJson(e);
            row["hidden"]=backgroundQuest;
            // Another mod's moment shows as its own kind, filed under its kind's category.
            if (IsModuleEvent(e)) { row["kind"]="module"; row["module"]=ModuleIdOf(e); row["moduleKind"]=ModuleKindOf(e); row["category"]=ModuleCategory(ModuleKindOf(e)); }
            row["text"]=Narrate(e,store.options.perspective,name);
            entries.push_back(std::move(row));
            if (backgroundQuest) { ++processed; continue; }
            const bool split=chapters.empty() || (automatic && chapters.size()<256 && (chapters.back()["entries"].size()>=24 ||
                e.days-chapters.back()["days"].get<double>()>=10 || (e.kind=="quest-start" && chapters.back()["entries"].size()>=8)));
            if (split) {
                std::string title=chapters.empty()?"A record begins":Title(e);
                if (title.empty()) title=
                    e.location.empty()?"The unfolding road":Ui("On the road through {0}",e.location);
                chapters.push_back({{"id",chapters.size()+1},{"title",title},{"rank",0},{"date",e.date},{"days",e.days},{"entries",Json::array()}});
            }
            // Named after its biggest moment so far; the first of equals keeps it. The first chapter stays "A record begins" until something big happens.
            if (const auto rank=Rank(e); rank>chapters.back()["rank"].get<int>() && (chapters.size()>1 || rank>=30)) {
                if (auto title=Title(e); !title.empty()) { chapters.back()["rank"]=rank; chapters.back()["title"]=std::move(title); }
            }
            chapters.back()["entries"].push_back(e.id);
            const std::string counted=IsModuleEvent(e) ? "module" : e.kind;
            counts[counted]=counts.value(counted,0u)+1;
            const auto index=[&](Json& list,auto& lookup,const std::string& key,const std::string& name,const std::string& context) {
                const auto found=lookup.find(key); std::size_t position=0;
                if(found==lookup.end()) {
                    position=list.size(); lookup.emplace(key,position);
                    list.push_back({{"key",key},{"name",name},{"context",context},{"race",e.race},{"affiliation",e.affiliation},
                        {"region",e.region},{"firstDate",e.date},{"events",Json::array()}});
                } else position=found->second;
                list[position]["events"].push_back(e.id);
            };
            if(e.kind=="named-death" && !e.subjectId.empty()) index(people,personIndex,e.subjectId,e.subject,
                store.options.perspective=="first" ? "I killed this person." : "The Dragonborn killed this person.");
            if(!e.locationId.empty()) index(places,placeIndex,"location:"+e.locationId,e.location,"Events recorded here");
            if(e.kind=="discovery") index(places,placeIndex,"discovery:"+std::to_string(e.id),e.subject,"Map discovery label; marker identity unavailable");
            ++processed;
        }
    }
    std::string Book::Markdown(const Store& store, std::string_view name) const {
        std::string text="# Your Story — "+MarkdownText(name)+"\n\nA record of observed events, not a reconstruction of unrecorded adventures.\n\n";
        for (const auto& chapter:chapters) {
            text+="## Chapter "+std::to_string(chapter["id"].get<unsigned>())+" — "+MarkdownText(chapter["title"].get<std::string>())+"\n\n";
            for (const auto& id:chapter["entries"]) {
                const auto& row=entries.at(id.get<std::size_t>()-1);
                if (store.options.dates && !row["date"].get<std::string>().empty()) text+="*"+MarkdownText(row["date"].get<std::string>())+"* — ";
                text+=MarkdownText(row["text"].get<std::string>())+"\n\n";
            }
        }
        if (store.dropped) text+="Recording reached its storage limit; some later events were not retained.\n";
        return text;
    }
}
