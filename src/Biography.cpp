#include "pch.h"
#include "JsonRead.h"
#include "Biography.h"
#include "UiText.h"
#include "NativeText.h"
#include "ModuleHost.h"
#include "ApiKey.h"
#include "GameThread.h"
#include <atomic>
#include <charconv>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <map>
#include <unordered_set>
#include <mutex>

namespace DovahHub::Biography
{
    bool JournalVisible(RE::TESQuest* quest) {
        if (!quest) return false;
        if (auto* player=RE::PlayerCharacter::GetSingleton()) for(auto* item:player->GetQuestLog()) if(item && item->owner==quest && item->hasLogEntry) return true;
        for (const auto* objective:quest->objectives) {
            if (!objective) continue;
            const auto state=objective->state.get();
            if (state!=RE::QUEST_OBJECTIVE_STATE::kDormant) return true;
        }
        return false;
    }
    namespace {
        Store store;
        Book book;
        Helpers helpers;
        std::mutex mutex;
        std::atomic<bool> installed{false}, ready{false}, enabled{false};
        std::atomic<unsigned> categories{All|Life}, pending{0};
        std::atomic<std::uint64_t> epoch{1}, token{1}, queueDropped{0};
        unsigned listening=0;
        bool loadedRecord=false;
        std::uint64_t exportCounter=0;
        std::string Clip(std::string_view value,std::size_t max=192) {
            if (value.size()<=max) return std::string(value);
            auto cut=max; while(cut && (static_cast<unsigned char>(value[cut])&0xC0)==0x80) --cut;
            return std::string(value.substr(0,cut));
        }
        std::string Name(const char* value) { return value ? Clip(value) : std::string{}; }
        bool Recording(unsigned category=All) { return installed.load() && ready.load() && enabled.load() && (categories.load()&category); }
        std::string Key(const RE::TESForm* form) { return form && helpers.key ? helpers.key(form) : std::string{}; }
        void Stamp(Event& event) {
            if (const auto* calendar=RE::Calendar::GetSingleton()) event.days=calendar->GetDaysPassed();
            if (helpers.date) event.date=Clip(helpers.date(),128);
            if (auto* player=RE::PlayerCharacter::GetSingleton()) if (auto* location=player->GetCurrentLocation()) {
                event.location=Name(location->GetName()); event.locationId=Key(location);
                if(location->parentLoc) event.region=Name(location->parentLoc->GetName());
            }
        }
        void BeginIfNeeded() {
            if (!store.events.empty() || !store.options.enabled) return;
            auto* player=RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Is3DLoaded()) return;
            Event event; event.kind="begin"; event.key="begin"; event.subject=Name(player->GetName());
            if (auto* race=player->GetRace()) event.race=Clip(Name(race->GetName()),160);
            event.value=player->GetLevel(); Stamp(event); store.Record(std::move(event));
        }
        std::function<void(std::uint64_t, const std::string&)> recorded;
        std::atomic<std::int64_t> lastLife{0};
        void Record(Event event, unsigned category=0, bool photo=false);
        // Look for new life facts. Runs off existing events (quest updates, player kills,
        // discoveries, opening the story), at most every 10 s.
        bool LifeDue(bool force) {
            const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
            auto last=lastLife.load();
            if (now-last<(force ? 2000 : 10000)) return false;
            return lastLife.compare_exchange_strong(last,now);
        }
        void LifeCheck(bool force=false) {
            if (!helpers.life || !Recording(Life) || !LifeDue(force)) return;
            const auto facts=helpers.life();  // outside the lock: it reads the other tabs
            std::vector<Event> told;
            { const std::lock_guard lock{mutex}; told=store.Notice(facts); }
            for (auto& event:told) Record(std::move(event));
        }
        // kMsgStoryEvent's JSON (DovahHub_API.h): the event as the story keeps it, with its sentence.
        Json StoryMessage(const Event& e, std::string_view perspective) {
            const bool module=IsModuleEvent(e);
            const auto kind=module ? ModuleKindOf(e) : e.kind;
            const unsigned category=module ? ModuleCategory(kind) : CategoryOf(kind);
            const char* categoryName=category==Life ? "life" : category==Progress ? "progress" : category==Quests ? "quests" :
                category==Exploration ? "exploration" : category==Combat ? "combat" : "";
            auto* player=RE::PlayerCharacter::GetSingleton();
            const char* name=player ? player->GetName() : nullptr;
            Json out{{"id",e.id},{"kind",kind},{"category",categoryName},{"source",module ? ModuleIdOf(e) : std::string("dovahhub")},
                {"module",module ? ModuleIdOf(e) : std::string()},{"key",e.key},{"subject",e.subject},{"subjectId",e.subjectId.empty() ? std::string() : ApiKey(e.subjectId)},
                {"detail",e.detail},{"value",e.value},{"location",e.location},{"region",e.region},{"date",e.date},{"days",e.days},
                {"text",Narrate(e,perspective,name ? name : "")}};
            // A milestone tier ("milestone:<title>:<tier>", kept as a life fact: "life:milestone:..."): the tier,
            // and its name in DovahHub's language.
            const std::string_view milestone=std::string_view(e.key).starts_with("life:") ? std::string_view(e.key).substr(5) : std::string_view(e.key);
            if (!module && e.kind=="milestone" && milestone.starts_with("milestone:")) {
                const auto at=milestone.rfind(':');
                const auto title=std::string(milestone.substr(10,at>10 ? at-10 : 0));
                int tier=0;
                if (at!=std::string_view::npos) std::from_chars(milestone.data()+at+1,milestone.data()+milestone.size(),tier);
                static constexpr const char* kNumerals[]={"I","II","III","IV","V"};
                if (tier>=1 && tier<=5 && !title.empty()) { out["tier"]=tier; out["title"]=NativeText::Phrase(title)+" "+kNumerals[tier-1]; }
            }
            return out;
        }
        void Record(Event event, unsigned category, bool photo) {
            if (!Recording(event.kind=="begin" ? All : category ? category : CategoryOf(event.kind))) return;
            if (CategoryOf(event.kind)==Life && !event.date.empty()) {
                // A life fact with its own date (a companion's first day with you): keep it.
                const auto days=event.days; auto date=event.date; auto place=event.location;
                Stamp(event); event.days=days; event.date=std::move(date); event.location=std::move(place); event.locationId.clear(); event.region.clear();
            } else Stamp(event);
            std::uint64_t id=0; std::string kind, message; bool notify=false;
            {
                const std::lock_guard lock{mutex};
                BeginIfNeeded();
                if (store.Record(std::move(event))) {
                    notify=store.options.notifications;
                    id=store.events.back().id; kind=store.events.back().kind;
                    message=StoryMessage(store.events.back(),store.options.perspective).dump(-1,' ',false,Json::error_handler_t::replace);
                }
            }
            // DHUB-276: the HUD notice after the story's lock, as every other call out of it is.
            if (notify) RE::SendHUDMessage::ShowHUDMessage(NativeText::Phrase("Your Story: a new event was recorded.").c_str());
            // Other mods hear it on the game thread (Dispatch takes it there), after the story kept it.
            if (!message.empty()) ModuleHost::Dispatch(DOVAHHUB_API::kMsgStoryEvent,message);
            if (id && recorded) recorded(id,photo ? std::string("module-photo") : kind);  // outside the lock
            if (id && CategoryOf(kind)!=Life) LifeCheck();
        }
        void Queue(unsigned category,std::function<void()> action) {
            if (!Recording(category)) return;
            if(pending.fetch_add(1)>=256) { --pending; ++queueDropped; return; }
            const auto boundary=epoch.load(), request=token.load();
            DovahHub::GameThread::Defer([category,boundary,request,action=std::move(action)]() {
                GameThread::Note("a Your Story event task");
                --pending;
                if (!Recording(category) || epoch.load()!=boundary || token.load()!=request) return;
                try { action(); } catch (const std::exception& e) { logger::warn("DovahHub: story event rejected: {}",e.what()); }
            });
        }
        // Quests that started before the player could see them: told as begun once they show in the
        // journal (most quests set their first journal stage just after starting). Game thread.
        std::unordered_set<RE::FormID> pendingStarts;
        void Quest(RE::FormID id,int started,bool failed,std::uint16_t stage=0) {
            auto* quest=RE::TESForm::LookupByID<RE::TESQuest>(id);
            if (!quest) return; // Named mod quests need not use vanilla quest-type conventions.
            const auto raw=Name(quest->GetFullName());
            const auto display=helpers.questText ? Clip(helpers.questText(quest,raw)) : raw;
            if (NaturalQuestName(display).empty()) return;
            const auto editor=quest->GetFormEditorID() ? std::string_view(quest->GetFormEditorID()) : std::string_view{};
            const bool journalVisible=JournalVisible(quest);
            auto* player=RE::PlayerCharacter::GetSingleton();
            const char* stageText=nullptr;
            if (player) for(auto* item:player->GetQuestLog()) if(item && item->owner==quest && item->hasLogEntry) {
                if (item->owningStage && item->owningStage->data.index==stage) stageText=item->GetLogEntry(quest);
            }
            // Menus, trackers and alias updaters never show in the journal: they aren't the player's story.
            if (!journalVisible) {
                if (started==1 && pendingStarts.size()<512) pendingStarts.insert(id);
                return;
            }
            const QuestEvidence evidence{!display.empty(),journalVisible,quest->startEventData!=nullptr,
                quest->data.flags.any(RE::QuestFlag::kExcludeFromExport),static_cast<int>(quest->GetType())};
            Event event; event.subject=NaturalQuestName(display); event.source=Clip(editor,256); event.questClass=QuestClassName(ClassifyQuest(evidence));
            event.subjectId=Key(quest);
            if (started!=1 && pendingStarts.erase(id)) {
                Event begun=event; begun.kind="quest-start"; Record(std::move(begun));
            }
            if (started==1) event.kind="quest-start";
            else if (quest->IsCompleted()) event.kind="quest-complete";
            else if (failed) event.kind="quest-fail";
            else {
                { const std::lock_guard lock{mutex}; if(!store.options.detailed) return; }
                if (started==0) event.kind="quest-stop";
                else {
                    if (stageText && *stageText) event.detail=Clip(helpers.questText ? helpers.questText(quest,stageText) : stageText,1024);
                    if (event.detail.empty()) return;
                    event.kind="quest-stage"; event.value=stage;
                }
            }
            Record(std::move(event));
        }
        class Sink final : public RE::BSTEventSink<RE::LevelIncrease::Event>, public RE::BSTEventSink<RE::SkillIncrease::Event>,
            public RE::BSTEventSink<RE::DragonSoulsGained::Event>, public RE::BSTEventSink<RE::LocationDiscovery::Event>,
            public RE::BSTEventSink<RE::TESQuestStartStopEvent>, public RE::BSTEventSink<RE::TESQuestStageEvent>, public RE::BSTEventSink<RE::TESDeathEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::LevelIncrease::Event* e,RE::BSTEventSource<RE::LevelIncrease::Event>*) override {
                if (e && e->player && Recording(Progress)) {
                    const auto id=e->player->GetFormID(); const auto level=e->newLevel;
                    Queue(Progress,[id,level]() { auto* player=RE::PlayerCharacter::GetSingleton(); if(!player || player->GetFormID()!=id) return;
                        {const std::lock_guard lock{mutex}; if(!store.options.detailed && level!=1 && level%5!=0) return;}
                        Event event; event.kind="level"; event.value=level; event.key="level:"+std::to_string(level); Record(std::move(event)); });
                } return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::SkillIncrease::Event* e,RE::BSTEventSource<RE::SkillIncrease::Event>*) override {
                if (e && e->player && Recording(Progress)) {
                    const auto id=e->player->GetFormID(); const auto skill=e->actorValue;
                    Queue(Progress,[id,skill]() { auto* player=RE::PlayerCharacter::GetSingleton(); const auto* name=helpers.skill ? helpers.skill(skill) : nullptr;
                        if(!player || player->GetFormID()!=id || !name) return;
                        const auto value=player->AsActorValueOwner()->GetBaseActorValue(skill);
                        if(value!=25 && value!=50 && value!=75 && value!=100) return;
                        Event event; event.kind="skill"; event.subject=name; event.value=static_cast<unsigned>(value); event.key="skill:"+event.subject+":"+std::to_string(event.value); Record(std::move(event)); });
                } return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::DragonSoulsGained::Event* e,RE::BSTEventSource<RE::DragonSoulsGained::Event>*) override {
                if(e && e->souls>0 && std::isfinite(e->souls)) Queue(Progress,[](){ Event event; event.kind="soul"; Record(std::move(event)); });
                return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::LocationDiscovery::Event* e,RE::BSTEventSource<RE::LocationDiscovery::Event>*) override {
                if(e && e->mapMarkerData && Recording(Exploration)) {
                    // Copy event-owned data now; never retain the marker pointer in a task.
                    const auto name=Name(e->mapMarkerData->locationName.GetFullName()), world=Name(e->worldspaceID);
                    const auto type=e->mapMarkerData->type.get();
                    bool detailed=false; {const std::lock_guard lock{mutex}; detailed=store.options.detailed;}
                    const bool notable=type==RE::MARKER_TYPE::kCity || type==RE::MARKER_TYPE::kTown || type==RE::MARKER_TYPE::kSettlement ||
                        type==RE::MARKER_TYPE::kNordicRuin || type==RE::MARKER_TYPE::kDwemerRuin || type==RE::MARKER_TYPE::kLandmark ||
                        type==RE::MARKER_TYPE::kDragonLair || type==RE::MARKER_TYPE::kShrine || type==RE::MARKER_TYPE::kDoomstone || type==RE::MARKER_TYPE::kOrcStronghold;
                    if(!name.empty() && (notable || detailed)) Queue(Exploration,[name,world]() {
                        Event event; event.kind="discovery"; event.subject=name; Stamp(event);
                        // No FormID exists in this event. Deduplicate only identical same-time evidence.
                        event.key="discovery:"+world+":"+name+":"+std::to_string(event.days); event.detail=world;
                        Record(std::move(event)); });
                } return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStartStopEvent* e,RE::BSTEventSource<RE::TESQuestStartStopEvent>*) override {
                if(e) { const auto id=e->formID; const bool started=e->started, failed=e->failed; Queue(Quests,[id,started,failed](){ Quest(id,started?1:0,failed); LifeCheck(); }); }
                return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent* e,RE::BSTEventSource<RE::TESQuestStageEvent>*) override {
                if(e) { const auto id=e->formID; const auto stage=e->stage; Queue(Quests,[id,stage](){ Quest(id,-1,false,stage); LifeCheck(); }); }
                return RE::BSEventNotifyControl::kContinue;
            }
            RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent* e,RE::BSTEventSource<RE::TESDeathEvent>*) override {
                if(e && e->dead && e->actorDying && e->actorKiller && Recording(Combat)) {
                    const auto victim=e->actorDying->GetFormID(), killer=e->actorKiller->GetFormID();
                    Queue(Combat,[victim,killer]() {
                        auto* player=RE::PlayerCharacter::GetSingleton(); auto* actor=RE::TESForm::LookupByID<RE::Actor>(victim);
                        if(!player || player->GetFormID()!=killer || !actor || !actor->IsDead()) return;
                        LifeCheck();
                        auto* base=actor->GetActorBase(); auto* race=actor->GetRace();
                        const bool dragon=race && race->HasKeywordString("ActorTypeDragon");
                        if(!base || (!dragon && !base->IsUnique())) return;
                        Event event; event.kind=dragon?"dragon":"named-death"; event.subject=Name(PersonName(actor)); event.subjectId=Key(base);
                        if(event.subject.empty()) return;
                        if(race) event.race=Clip(Name(race->GetName()),160);
                        actor->VisitFactions([&](RE::TESFaction* faction,std::int8_t rank){ if(event.affiliation.empty() && faction && rank>=0) event.affiliation=Clip(Name(faction->GetName()),160); return false; });
                        Stamp(event); event.key="death:"+std::to_string(victim)+":"+std::to_string(event.days); Record(std::move(event));
                    });
                } return RE::BSEventNotifyControl::kContinue;
            }
        } sink;
        template<class T> void Toggle(RE::BSTEventSource<T>* source,bool on) {
            if(!source) return; auto* listener=static_cast<RE::BSTEventSink<T>*>(&sink);
            if(on) source->AddEventSink(listener); else source->RemoveEventSink(listener);
        }
        void Reconcile() {
            const unsigned wanted=Recording() ? categories.load() : 0;
            const auto changed=wanted^listening;
            if(changed&Progress) {
                Toggle(RE::LevelIncrease::GetEventSource(),wanted&Progress); Toggle(RE::SkillIncrease::GetEventSource(),wanted&Progress);
                Toggle(RE::DragonSoulsGained::GetEventSource(),wanted&Progress);
            }
            if(changed&Exploration) Toggle(RE::LocationDiscovery::GetEventSource(),wanted&Exploration);
            if(auto* source=RE::ScriptEventSourceHolder::GetSingleton()) {
                if(changed&Quests) { Toggle(source->GetEventSource<RE::TESQuestStartStopEvent>(),wanted&Quests); Toggle(source->GetEventSource<RE::TESQuestStageEvent>(),wanted&Quests); }
                if(changed&Combat) Toggle(source->GetEventSource<RE::TESDeathEvent>(),wanted&Combat);
            }
            listening=wanted;
        }
        Json Character() {
            Json result={{"name","Your character"},{"race",""},{"level",0},{"location",""},{"playtime",nullptr},{"factions",Json::array()}};
            if(auto* player=RE::PlayerCharacter::GetSingleton();player && player->Is3DLoaded()) {
                result["name"]=Name(player->GetName()); result["level"]=player->GetLevel();
                if(auto* race=player->GetRace()) result["race"]=Name(race->GetName());
                if(auto* location=player->GetCurrentLocation()) result["location"]=Name(location->GetName());
                if(const auto* calendar=RE::Calendar::GetSingleton()) result["day"]=static_cast<unsigned>(calendar->GetDaysPassed())+1;
                if(helpers.totals) result["totals"]=helpers.totals();
                player->VisitFactions([&](RE::TESFaction* faction,std::int8_t rank) {
                    if(faction && rank>=0 && faction->GetName() && *faction->GetName()) {
                        if(result["factions"].size()<64) result["factions"].push_back(Name(faction->GetName()));
                        else result["factionsLimited"]=true;
                    } return false;
                });
            } return result;
        }
    }
    void OnRecorded(std::function<void(std::uint64_t, const std::string&)> callback) { recorded=std::move(callback); }
    ModuleAnswer Accept(const ModuleMoment& moment) {
        if (!installed.load() || !ready.load()) return ModuleAnswer::NoSave;
        if (!Recording(ModuleCategory(moment.kind))) return ModuleAnswer::Refused;
        const std::lock_guard lock{mutex};
        for (const auto& e:store.events) if (e.key==moment.event.key) return ModuleAnswer::Duplicate;
        return ModuleAnswer::Ok;
    }
    void Tell(ModuleMoment moment, const std::function<std::string(double)>& a_date) {
        auto event=std::move(moment.event);
        const auto* calendar=RE::Calendar::GetSingleton();
        const double now=calendar ? calendar->GetDaysPassed() : 0.0;
        // A day the module gave, if it isn't in the future: kept as the moment's own date, as a life fact's is.
        if (moment.days>=0 && moment.days<=now && a_date) { event.days=moment.days; event.date=Clip(a_date(moment.days),128); }
        Record(std::move(event),ModuleCategory(moment.kind),moment.photo);
    }
    void Configure(Helpers value,bool present) { helpers=std::move(value); installed=present; Reconcile(); }
    void SetReady(bool value) {
        if(value) { const std::lock_guard lock{mutex}; enabled=store.options.enabled; categories=store.options.categories|Life; }
        ready=value; ++token;
        DovahHub::GameThread::Defer([](){ Reconcile(); });
    }
    std::uint64_t Epoch() { return epoch.load(); }
    // DHUB-95: the Map's Your Story layer. Events that name a place, newest last; nothing else is touched.
    Json Located(std::size_t limit) {
        Json out=Json::array();
        if(!installed.load() || !ready.load()) return out;
        const std::lock_guard lock{mutex};
        const auto& events=store.events;
        for(std::size_t i=events.size()>limit?events.size()-limit:0;i<events.size();++i) {
            const auto& e=events[i];
            if(e.locationId.empty()) continue;
            out.push_back({{"id",e.id},{"kind",e.kind},{"subject",e.subject},{"detail",e.detail},{"source",e.source},{"locationId",e.locationId},{"location",e.location},{"date",e.date},{"days",e.days}});
        }
        return out;
    }
    // Quest lines recorded before only the journal counted: a quest the journal never showed, of no
    // type or a misc type, is hidden from now on (kept, so nothing is lost). Game thread.
    void HideUnseenQuests() {
        if (!helpers.form) return;
        bool changed=false;
        const std::lock_guard lock{mutex};
        for (auto& e:store.events) {
            if (!e.kind.starts_with("quest-") || e.subjectId.empty() || IsHiddenQuest(QuestClassFromName(e.questClass))) continue;
            auto* quest=helpers.form(e.subjectId) ? helpers.form(e.subjectId)->As<RE::TESQuest>() : nullptr;
            if (!quest) continue;
            const auto type=static_cast<int>(quest->GetType());
            if ((type==0 || type==6) && !JournalVisible(quest)) { e.questClass="background"; changed=true; }
        }
        if (changed) { ++store.generation; ++store.revision; }
    }
    Json Snapshot(const Json& query) {
        const bool available=installed.load() && ready.load();
        Json character=available ? Character() : Json{{"name","Your character"}};
        {
        const std::lock_guard lock{mutex};
        if(available) { BeginIfNeeded(); }
        }
        if(available) LifeCheck(true);  // opening the story notices what changed (outside the lock)
        if(available) HideUnseenQuests();
        {
        const std::lock_guard lock{mutex};
        if(available) book.Sync(store,DovahHub::JsonRead::Value(character, "name",std::string("Your character")));
        const auto view=DovahHub::JsonRead::Value(query, "view",std::string("overview"));
        const auto page=(std::min)(DovahHub::JsonRead::Value(query, "page",0u),64u);
        const auto category=DovahHub::JsonRead::Value(query, "category",0u);
        auto search=Clip(DovahHub::JsonRead::Value(query, "search",std::string{}),320); // Up to 80 UTF-16 input characters, including non-ASCII names.
        const auto lower=[](std::string text){ std::ranges::transform(text,text.begin(),[](unsigned char c){ return static_cast<char>(std::tolower(c)); }); return text; };
        search=lower(search);
        Json rows=Json::array(), chapterList=Json::array(), latest=Json::array(), related=Json::array();
        std::vector<const Json*> filtered;
        std::uint64_t selectedChapter=0;
        const auto select=[&](const Json& source) {
            for(const auto& row:source) {
                if(DovahHub::JsonRead::Value(row, "hidden",false) && search.empty()) continue;
                if(!search.empty() && lower(row.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace)).find(search)==std::string::npos) continue;
                if(view=="timeline" && category && !(DovahHub::JsonRead::Value(row, "category",CategoryOf(DovahHub::JsonRead::Value(row, "kind",std::string{})))&category)) continue;
                filtered.push_back(&row);
            }
        };
        if(available) {
            for(const auto& chapter:book.Chapters()) chapterList.push_back({{"id",chapter["id"]},{"title",chapter["title"]},{"date",chapter["date"]},{"count",chapter["entries"].size()}});
            const auto& entries=book.Entries();
            for(std::size_t i=entries.size()>5?entries.size()-5:0;i<entries.size();++i) if(!DovahHub::JsonRead::Value(entries[i], "hidden",false) || !search.empty()) latest.push_back(entries[i]);
            if(view=="people" || view=="places") {
                const auto& source=view=="people"?book.People():book.Places(); select(source);
                const auto entity=DovahHub::JsonRead::Value(query, "entity",std::string{});
                for(const auto& row:source) if(row["key"]==entity) {
                    const auto& ids=row["events"];
                    for(std::size_t i=ids.size()>32?ids.size()-32:0;i<ids.size();++i) related.push_back(entries.at(ids[i].get<std::size_t>()-1));
                }
            } else if(view=="chapters" && !book.Chapters().empty()) {
                const auto chosen=DovahHub::JsonRead::Value(query, "chapter",std::uint64_t{0});
                const Json* chapter=&book.Chapters().back();
                for(const auto& candidate:book.Chapters()) if(candidate["id"]==chosen) chapter=&candidate;
                selectedChapter=chapter->at("id");
                for(const auto& id:chapter->at("entries")) if(!DovahHub::JsonRead::Value(entries.at(id.get<std::size_t>()-1),"hidden",false) || !search.empty()) filtered.push_back(&entries.at(id.get<std::size_t>()-1));
            } else if(view=="timeline") select(entries);
        }
        // Three or more discoveries in a row read as one travel passage (not while searching).
        std::vector<Json> display;
        const bool group=view=="chapters" || (view=="timeline" && search.empty() && !category);
        const auto name=DovahHub::JsonRead::Value(character, "name",std::string("Your character"));
        for(std::size_t i=0;i<filtered.size();) {
            std::size_t end=i;
            while(group && end<filtered.size() && filtered[end]->value("kind",std::string{})=="discovery") ++end;
            if(end-i>=3) {
                std::vector<std::string> places; std::map<std::string,std::size_t> where; Json ids=Json::array();
                for(std::size_t j=i;j<end;++j) {
                    places.push_back(filtered[j]->value("subject",std::string{})); ids.push_back(filtered[j]->at("id"));
                    if(const auto place=filtered[j]->value("location",std::string{}); !place.empty()) ++where[place];
                }
                std::string common;
                for(const auto& [place,count]:where) if(count*2>=places.size() && (common.empty() || count>where[common])) common=place;
                const auto& first=*filtered[i]; const auto& last=*filtered[end-1];
                display.push_back({{"id",first["id"]},{"ids",std::move(ids)},{"kind","travel"},{"subject",common},{"places",places},
                    {"location",common},{"date",first["date"]},{"dateEnd",last["date"]},{"days",first["days"]},
                    {"text",NarrateTravel(places,common,store.options.perspective,name)}});
                i=end; continue;
            }
            auto row=*filtered[i];
            if(view=="people" || view=="places") { row["count"]=row["events"].size(); row.erase("events"); }
            display.push_back(std::move(row)); ++i;
        }
        const auto pages=std::max<std::size_t>(1,(display.size()+63)/64);
        const auto actualPage=std::min<std::size_t>(page,pages-1);
        for(std::size_t i=actualPage*64;i<(std::min)(display.size(),(actualPage+1)*64);++i) rows.push_back(std::move(display[i]));
        return {{"available",available},{"epoch",epoch.load()},{"revision",store.revision},{"options",OptionsJson(store.options)},
            {"character",std::move(character)},{"rows",std::move(rows)},{"chapterList",std::move(chapterList)},{"latest",std::move(latest)},
            {"related",std::move(related)},{"counts",available?book.Counts():Json::object()},{"totalEvents",available?store.events.size():0},
            {"view",view},{"page",actualPage},{"pages",pages},{"total",display.size()},{"chapter",selectedChapter},
            {"dropped",store.dropped},{"queueDropped",queueDropped.load()}};
        }
    }
    Json Entry(std::uint64_t id) {
        const std::lock_guard lock{mutex};
        const auto& entries=book.Entries();
        if(!id || id>entries.size()) return nullptr;
        return entries.at(id-1);
    }
    std::string Change(const Json& data) {
        if(!installed || !ready) return "Load a save with the Your Story module installed first.";
        Options next;
        if(!data.is_object() || !data.contains("epoch") || data["epoch"]!=epoch.load() || !ReadOptions(DovahHub::JsonRead::Value(data, "options",Json{}),next)) return "The story changed or the settings were invalid. Refresh and try again.";
        next.chosen=true;  // set by the player, so loading never turns it back on
        { const std::lock_guard lock{mutex};
            if(next.enabled && !store.options.enabled) store.baselined=false;  // what happened while off is not told as new
            store.options=next; ++store.revision; enabled=next.enabled; categories=next.categories|Life; ++token; }
        Reconcile(); return {};
    }
    std::string Export(const Json& data) {
        if(!installed || !ready || !data.is_object() || !data.contains("epoch") || data["epoch"]!=epoch.load()) return "Refresh this story before exporting.";
        const auto format=DovahHub::JsonRead::Value(data, "format",std::string{}); if(format!="json" && format!="markdown") return "Unsupported export format.";
        const auto directory=SKSE::log::log_directory(); if(!directory) return "The SKSE output directory is unavailable.";
        const auto character=Character(); std::string contents;
        // The page writes the Markdown in its language; native's own is English, for a page that sends none.
        const bool fromPage=format=="markdown" && data.contains("text") && data["text"].is_string() && !data["text"].get_ref<const std::string&>().empty();
        if(fromPage) contents=data["text"].get<std::string>().substr(0,kMaxBytes);
        else { const std::lock_guard lock{mutex}; book.Sync(store,DovahHub::JsonRead::Value(character, "name",std::string("Your character")));
            contents=format=="json" ? store.Encode() : book.Markdown(store,DovahHub::JsonRead::Value(character, "name",std::string("Your character"))); }
        logger::info("DovahHub: story export ({}{}, {} bytes)",format,fromPage ? " in the page's language" : "",contents.size());
        const auto folder=*directory / "DovahHub" / "Stories"; std::error_code error;
        std::filesystem::create_directories(folder,error); if(error) return "Could not create the story export folder.";
        const auto stamp=std::chrono::system_clock::now().time_since_epoch().count();
        std::filesystem::path path; HANDLE output=INVALID_HANDLE_VALUE;
        for(unsigned attempt=0;attempt<32;++attempt) {
            path=folder / ("YourStory-"+std::to_string(stamp)+"-"+std::to_string(++exportCounter)+(format=="json"?".json":".md"));
            output=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
            if(output!=INVALID_HANDLE_VALUE) break;
            if(GetLastError()!=ERROR_FILE_EXISTS && GetLastError()!=ERROR_ALREADY_EXISTS) break;
        }
        if(output==INVALID_HANDLE_VALUE) return "The story export could not be created.";
        DWORD written=0;
        const bool success=WriteFile(output,contents.data(),static_cast<DWORD>(contents.size()),&written,nullptr) && written==contents.size();
        CloseHandle(output);
        if(!success) return "The story export could not be written completely.";
        return Ui("Exported to {0}",path.string());
    }
    Json ExportBook(const Json& data) {
        if(!installed || !ready || !data.is_object() || !data.contains("epoch") || data["epoch"]!=epoch.load()) return {{"error","Refresh this story before exporting."}};
        const auto character=Character(); const auto name=DovahHub::JsonRead::Value(character, "name",std::string("Your character"));
        // A book of its own, told again from the first event, so every line's making is caught.
        Book fresh; std::vector<UiText::Entry> built; bool dates=false, dropped=false;
        { const std::lock_guard lock{mutex}; const UiText::Capture capture{built}; fresh.Sync(store,name); dates=store.options.dates; dropped=store.dropped!=0; }
        Json chapters=Json::array();
        for(const auto& chapter:fresh.Chapters()) {
            Json rows=Json::array();
            for(const auto& id:chapter["entries"]) {
                const auto& row=fresh.Entries().at(id.get<std::size_t>()-1);
                rows.push_back({{"date",DovahHub::JsonRead::Value(row, "date",std::string{})},{"text",DovahHub::JsonRead::Value(row, "text",std::string{})}});
            }
            chapters.push_back({{"id",chapter["id"]},{"title",chapter["title"]},{"entries",std::move(rows)}});
        }
        Json learn=Json::array();
        for(const auto& e:built) learn.push_back({{"s",e.text},{"t",e.templ},{"a",e.parts}});
        logger::info("DovahHub: story export book: {} chapters, {} lines built",chapters.size(),built.size());
        return {{"name",name},{"dates",dates},{"dropped",dropped},{"chapters",std::move(chapters)},{"learn",std::move(learn)}};
    }
    void Save(SKSE::SerializationInterface* api) {
        const std::lock_guard lock{mutex}; const auto text=store.Encode();
        if(text.size()>kMaxBytes || !api->OpenRecord(kRecord,1) || !api->WriteRecordData(text.data(),static_cast<std::uint32_t>(text.size()))) logger::error("DovahHub: biography co-save write failed");
    }
    void Load(SKSE::SerializationInterface* api,std::uint32_t version,std::uint32_t length) {
        if(version!=1 || length>kMaxBytes) { logger::warn("DovahHub: unsupported biography co-save size/version"); return; }
        std::string text(length,'\0'); if(api->ReadRecordData(text.data(),length)!=length) return;
        const std::lock_guard lock{mutex};
        if(loadedRecord) { logger::warn("DovahHub: duplicate biography co-save record ignored"); return; }
        if(!store.Decode(text)) { logger::warn("DovahHub: invalid biography co-save rejected"); return; }
        loadedRecord=true; book.Clear(); enabled=store.options.enabled; categories=store.options.categories|Life;
    }
    void Revert() {
        ready=false; enabled=false; ++epoch; ++token; queueDropped=0;
        {const std::lock_guard lock{mutex}; store.Clear(); book.Clear(); loadedRecord=false;}
        DovahHub::GameThread::Defer([](){ pendingStarts.clear(); Reconcile(); });
    }
}
