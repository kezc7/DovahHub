#ifndef DOVAHHUB_BIOGRAPHY_TEST
#include "pch.h"
#endif
#include "BiographyState.h"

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
        std::string NarrateModule(const Event& e, const std::string& who, std::string_view perspective) {
            if (e.source.ends_with(":line")) return e.detail;
            const auto kind=ModuleKindOf(e);
            const std::string me=perspective=="first" ? "me" : who;
            std::string text;
            if (kind=="joined") text=e.subject+" joined "+me;
            else if (kind=="acquired") text=who+" came by "+e.subject;
            else if (kind=="lost") text=who+" lost "+e.subject;
            else if (kind=="built") text=who+" built "+e.subject;
            else if (kind=="achieved") text=who+" achieved "+e.subject;
            else if (kind=="found") text=who+" found "+e.subject;
            else if (kind=="defeated") text=who+" defeated "+e.subject;
            else return e.detail;
            return text+(e.detail.empty() ? "" : ", "+e.detail)+".";
        }
    }
    std::string Narrate(const Event& e, std::string_view perspective, std::string_view name) {
        const std::string who=perspective=="first" ? "I" : name.empty() ? "The Dragonborn" : std::string(name);
        if (IsModuleEvent(e)) return NarrateModule(e,who,perspective);
        const auto questClass=QuestClassFromName(e.questClass);
        if (e.kind.starts_with("quest-") && IsHiddenQuest(questClass)) return HiddenQuestText(e);
        std::string text;
        if (e.kind=="begin") return (perspective=="first" ? "My record begins here as " : perspective=="chronicle" ? "The record opens with " : "The record begins with ")+e.subject+(e.race.empty()?"":", a "+e.race)+", at level "+std::to_string(e.value)+". Earlier adventures are not reconstructed.";
        if (e.kind=="quest-start") text=perspective=="chronicle" ? "The journey began with "+QuestLabel(e)+"." : who+" began "+QuestLabel(e)+".";
        else if (e.kind=="quest-complete") text=perspective=="chronicle" ? "The journey reached the end of "+QuestLabel(e)+"." : who+" completed "+QuestLabel(e)+".";
        else if (e.kind=="quest-fail") text="The quest "+QuestLabel(e)+" ended in failure.";
        else if (e.kind=="quest-stop") text="The path of "+QuestLabel(e)+" came to an end.";
        else if (e.kind=="quest-stage") text="The journal for "+QuestLabel(e)+" moved on"+(e.detail.empty()?"":" — "+e.detail)+".";
        else if (e.kind=="level") text=who+" reached level "+std::to_string(e.value)+".";
        else if (e.kind=="skill") text=who+" reached "+std::to_string(e.value)+" in "+e.subject+".";
        else if (e.kind=="discovery") text=who+" discovered "+e.subject+".";
        else if (e.kind=="soul") text=perspective=="first" ? "I claimed another dragon soul." : perspective=="chronicle" ? "Another dragon soul was claimed." : who+" claimed another dragon soul.";
        else if (e.kind=="dragon" || e.kind=="named-death") text=who+" killed "+e.subject+".";
        // Life events, read from Family, Homes, Together and Milestones.
        else if (e.kind=="marriage") text=who+" married "+e.subject+".";
        else if (e.kind=="adoption") text=e.detail=="adopted" ? who+" adopted "+e.subject+"." : who+" welcomed "+e.subject+" into the family.";
        else if (e.kind=="home") text=e.subject+" became "+(perspective=="first" ? std::string("my") : who+"'s")+" home.";
        else if (e.kind=="companion") text=e.subject+" began travelling with "+(perspective=="first" ? std::string("me") : who)+".";
        else if (e.kind=="milestone") text=who+" earned "+e.subject+(e.detail.empty() ? std::string(".") : ", with "+std::to_string(e.value)+" "+e.detail+".");
        return text;
    }
    std::string NarrateTravel(const std::vector<std::string>& places, std::string_view where, std::string_view perspective, std::string_view name) {
        const std::string who=perspective=="first" ? "I" : name.empty() ? "The Dragonborn" : std::string(name);
        std::string list;
        const auto shown=places.size()>3 ? std::size_t{3} : places.size();
        for (std::size_t i=0;i<shown;++i) list+=(i==0 ? "" : (i+1==shown && places.size()<=3) ? " and " : ", ")+places[i];
        if (places.size()>3) { const auto more=places.size()-3; list+=" and "+std::to_string(more)+" more place"+(more==1 ? "" : "s"); }
        std::string text;
        if (perspective=="chronicle") text=where.empty() ? "The road led on through "+list+"." : "The road crossed "+std::string(where)+", reaching "+list+".";
        else text=where.empty() ? who+" travelled on, discovering "+list+"." : who+" explored "+std::string(where)+", discovering "+list+".";
        return text;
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
            if (kind=="joined") return e.subject+" Joins the Road";
            if (kind=="lost") return "Farewell, "+e.subject;
            if (kind=="defeated") return "The Fall of "+e.subject;
            if (kind=="found") return "Finding "+e.subject;
            return e.subject;
        }
        if (e.kind=="dragon") return e.subject.find("Dragon")!=std::string::npos ? "The Dragon "+(e.location.empty() ? std::string("in the Wilds") : "at "+e.location) : "The Fall of "+e.subject;
        if (e.kind=="marriage") return "Wed to "+e.subject;
        if (e.kind=="adoption") return e.subject+" Comes Home";
        if (e.kind=="quest-complete") return NaturalQuestName(e.subject).empty() ? "A Quest Remembered" : NaturalQuestName(e.subject);
        if (e.kind=="home") return "A Home in "+e.subject;
        if (e.kind=="named-death") return "The Death of "+e.subject;
        if (e.kind=="companion") return e.subject+" Joins the Road";
        if (e.kind=="skill") return e.value>=100 ? "Master of "+e.subject : "Growing in "+e.subject;
        if (e.kind=="milestone") return e.subject;
        if (e.kind=="quest-start") return NaturalQuestName(e.subject).empty() ? "A New Quest" : NaturalQuestName(e.subject);
        if (e.kind=="level") return "Level "+std::to_string(e.value);
        if (e.kind=="discovery") return "Into "+e.subject;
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
                    e.location.empty()?"The unfolding road":"On the road through "+e.location;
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
