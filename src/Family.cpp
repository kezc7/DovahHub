#include "pch.h"
#include "JsonRead.h"
#include "UiText.h"
#include "Family.h"
#include "ApiKey.h"
#include "ModuleHost.h"
#include "api/DovahHub_API.h"
#include <algorithm>
#include <cctype>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace DovahHub::Family
{
    namespace
    {
        using Json=nlohmann::json;
        State state;
        std::uint64_t epoch=1; // runtime save boundary, never a family identity
        std::mutex mutex;
        std::optional<std::unordered_set<RE::FormID>> candidates;
        std::string sentSignature;  // what modules last heard the family was (DHUB-79); under mutex
        bool storageSearched=false;
        RE::FormID storageQuest=0;
        std::chrono::steady_clock::time_point lastScan{};  // DHUB-190: the unbound rescan throttle, reset on Revert
        constexpr std::uint32_t kVersion=1;
        constexpr std::uint32_t kMaxBytes=512*1024;

        // DHUB-79: modules hear kMsgFamilyChanged when what GetFamilyJson gives changes. Called under mutex; the message is
        // sent by the caller after the lock is released, since a module may read the family as soon as it hears.
        bool FamilyChangedLocked()
        {
            auto signature=ApiSignature(state);
            if (signature==sentSignature) return false;
            sentSignature=std::move(signature);
            return true;
        }
        void TellModules(const char* reason)
        {
            logger::info("DovahHub: family changed ({}); modules told", reason);
            DovahHub::ModuleHost::Dispatch(DOVAHHUB_API::kMsgFamilyChanged, Json({{"reason",reason}}).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace));
        }

        std::string Lower(std::string_view value)
        {
            std::string out(value);
            std::ranges::transform(out,out.begin(),[](unsigned char c){ return static_cast<char>(std::tolower(c)); });
            return out;
        }
        std::string Name(RE::Actor* actor)
        {
            const char* name=PersonName(actor);
            return name && *name ? name : "Unknown NPC";
        }
        Json ActorInfo(RE::Actor* actor)
        {
            Json out={{"actor",actor->GetFormID()},{"name",Name(actor)},{"dead",actor->IsDead()},
                {"loaded",actor->Is3DLoaded()},{"disabled",actor->IsDisabled()},{"race",""},{"location",""}};
            if (auto* race=actor->GetRace(); race && race->GetName()) out["race"]=race->GetName();
            if (auto* location=actor->GetCurrentLocation(); location && location->GetName()) out["location"]=location->GetName();
            return out;
        }
        RE::TESQuest* Quest(std::string_view editor)
        {
            if (auto* quest=RE::TESForm::LookupByEditorID<RE::TESQuest>(editor)) return quest;
            if (auto* data=RE::TESDataHandler::GetSingleton()) {
                for (auto* quest:data->GetFormArray<RE::TESQuest>()) {
                    if (quest && quest->GetFormEditorID() && editor==quest->GetFormEditorID()) return quest;
                }
            }
            return nullptr;
        }
        void ImportAliases(const char* editor, Json& providers)
        {
            auto* quest=Quest(editor);
            if (!quest) return;
            std::size_t found=0;
            for (auto* alias:quest->aliases) {
                if (!alias || std::string_view(alias->GetTypeString().c_str())!="Ref") continue;
                const std::string label=Lower(alias->aliasName.c_str());
                const bool child=label.size()>5 && label.starts_with("child") &&
                    std::all_of(label.begin()+5,label.end(),[](unsigned char c){return std::isdigit(c)!=0;});
                const bool spouse=label=="spouse" || (std::string_view(editor)=="RelationshipMarriageFIN" && label=="loveinterest");
                if (!child && !spouse) continue;
                auto* actor=static_cast<RE::BGSRefAlias*>(alias)->GetActorReference();
                if (!actor || actor->IsPlayerRef() || actor->IsDeleted()) continue;
                Member m;
                m.actor=actor->GetFormID(); m.name=Name(actor); m.role=child ? "child" : "spouse";
                m.stage=child ? "child" : "adult"; m.parentage=child ? "adopted" : "unspecified";
                m.adopted=child; m.source=child ? "Hearthfire" : "Marriage quest";
                m.sourceKey="actor:"+std::to_string(m.actor);
                Import(state,m); ++found;
            }
            providers.push_back({{"name",editor},{"status",DovahHub::Ui("{0} occupied family aliases read",found)}});
        }
        RE::BSTSmartPointer<RE::BSScript::Object> FertilityStorage()
        {
            auto* data=RE::TESDataHandler::GetSingleton();
            auto* vm=RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto* policy=vm ? vm->GetObjectHandlePolicy() : nullptr;
            RE::BSTSmartPointer<RE::BSScript::Object> object;
            if (!data || !policy || !data->LookupModByName("Fertility Mode.esm")) return object;
            const auto bind=[&](RE::TESQuest* quest) {
                if (!quest) return false;
                const auto handle=policy->GetHandleForObject(RE::TESQuest::FORMTYPE,quest);
                return handle!=policy->EmptyHandle() && vm->FindBoundObject(handle,"_JSW_BB_Storage",object) && object;
            };
            if (storageSearched) { (void)bind(RE::TESForm::LookupByID<RE::TESQuest>(storageQuest)); return object; }
            // Your Story reads Family often; don't rescan every quest each time while it's unbound. DHUB-190: lastScan
            // is reset with the rest on Revert, so another save gets its scan at once.
            const auto now=std::chrono::steady_clock::now();
            if (lastScan.time_since_epoch().count() && now-lastScan<std::chrono::seconds(30)) return object;
            lastScan=now;
            storageSearched=true;
            for (auto* quest:data->GetFormArray<RE::TESQuest>()) {
                if (bind(quest)) { storageQuest=quest->GetFormID(); break; }
            }
            // A script can be unbound before its first initialization. A
            // later explicit refresh may discover it; no polling is added.
            if (!object) storageSearched=false;
            return object;
        }
        RE::BSTSmartPointer<RE::BSScript::Array> Array(RE::BSScript::Object& object, const char* key)
        {
            const auto* value=object.GetProperty(key);
            return value && value->IsArray() ? value->GetArray() : RE::BSTSmartPointer<RE::BSScript::Array>{};
        }
        void ImportFertility(Json& providers)
        {
            auto* data=RE::TESDataHandler::GetSingleton();
            if (!data || !data->LookupModByName("Fertility Mode.esm")) {
                providers.push_back({{"name","Fertility integrations"},{"status","Not installed; manual family works without them"}}); return;
            }
            auto object=FertilityStorage();
            auto names=object ? Array(*object,"PlayerChildName") : RE::BSTSmartPointer<RE::BSScript::Array>{};
            auto stages=object ? Array(*object,"PlayerChildTrainingStatus") : RE::BSTSmartPointer<RE::BSScript::Array>{};
            auto indices=object ? Array(*object,"PlayerChildActorIndex") : RE::BSTSmartPointer<RE::BSScript::Array>{};
            auto refs=object ? Array(*object,"SpawnedChildActorRefs") : RE::BSTSmartPointer<RE::BSScript::Array>{};
            if (!names || !stages || !indices || !refs || names->size()>kMaxMembers || stages->size()!=names->size() || indices->size()!=names->size()) {
                providers.push_back({{"name","Fertility Mode / FM+"},{"status","Unverified or unavailable registry schema; use manual family assignment"}}); return;
            }
            // A small child has no actor slot in the registry. Fertility Mode names the spawned child
            // on the reference, so a loaded actor of its own whose shown name is exactly the record's
            // is that child; a name two of them share binds nobody.
            std::unordered_map<std::string, RE::FormID> spawned;
            if (auto* lists=RE::ProcessLists::GetSingleton()) lists->ForAllActors([&](RE::Actor* actor) {
                auto* base=actor ? actor->GetActorBase() : nullptr;
                auto* file=base ? base->GetFile(0) : nullptr;
                const char* name=actor ? PersonName(actor) : nullptr;
                if (file && name && *name && std::string_view(file->GetFilename())=="Fertility Mode.esm" && !actor->IsDeleted()) {
                    const auto [it,added]=spawned.emplace(name,actor->GetFormID());
                    if (!added) it->second=0;
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            std::unordered_set<std::string> uniqueNames;
            std::unordered_set<RE::FormID> uniqueActors;
            std::vector<Member> discovered;
            for (std::uint32_t i=0;i<names->size();++i) {
                if (!(*names)[i].IsString() || !(*stages)[i].IsInt() || !(*indices)[i].IsInt()) { discovered.clear(); break; }
                Member m; m.name=std::string((*names)[i].GetString()); m.source="Fertility Mode Reloaded";
                // This inspected registry requires unique child names.
                m.sourceKey="fmr-child:"+m.name;
                // The registry has the child and their life stage, not who the parents are.
                m.parentage="unspecified";
                const auto stage=(*stages)[i].GetSInt();
                if (!ReadReloadedStage(stage,m) || !uniqueNames.insert(m.name).second || !Validate(m).empty()) { discovered.clear(); break; }
                const auto index=(*indices)[i].GetSInt();
                // These are adult actor slots, not the small child's actor.
                if (stage==2 && index>=0 && static_cast<std::uint32_t>(index)<refs->size() && (*refs)[static_cast<std::uint32_t>(index)].IsObject()) {
                    if (auto* actor=(*refs)[static_cast<std::uint32_t>(index)].Unpack<RE::Actor*>(); actor && !actor->IsPlayerRef() && !actor->IsDeleted()) m.actor=actor->GetFormID();
                }
                if (!m.actor) {
                    if (const auto it=spawned.find(m.name); it!=spawned.end() && it->second && !uniqueActors.contains(it->second)) {
                        m.actor=it->second;
                        static std::unordered_set<std::string> logged;  // Family is read often
                        if (logged.insert(m.name).second) logger::info("DovahHub: family: Fertility Mode child {} is {:08X}, by their shown name", m.name, m.actor);
                    }
                }
                if (m.actor && !uniqueActors.insert(m.actor).second) { discovered.clear(); break; }
                discovered.push_back(std::move(m));
            }
            if (discovered.size()!=names->size()) {
                providers.push_back({{"name","Fertility Mode Reloaded"},{"status","Ambiguous or invalid registry; no automatic changes made"}}); return;
            }
            for (const auto& m:discovered) Import(state,m);
            providers.push_back({{"name","Fertility Mode Reloaded"},{"status",DovahHub::Ui("{0} registry children read; historical other parents need confirmation",discovered.size())}});
            if (data->LookupModByName("Fertility Adventures.esp")) providers.push_back({{"name","Fertility Adventures"},{"status","Manual assignment available; unique-child reader not verified"}});
        }
    }
    nlohmann::json Snapshot(bool quiet)
    {
        bool found=false;
        Json out;
        {
        const std::lock_guard lock{mutex};
        auto* player=RE::PlayerCharacter::GetSingleton();
        const bool available=player && player->Is3DLoaded();
        out={{"available",available},{"epoch",epoch},{"player",{{"name",available ? Name(player) : "Your character"},
            {"refId",available ? player->GetFormID() : 0},{"loaded",available}}},
            {"members",Json::array()},{"providers",Json::array()}};
        if (!available) return out;
        ImportAliases("BYOHRelationshipAdoption",out["providers"]);
        ImportAliases("RelationshipMarriageFIN",out["providers"]);
        ImportFertility(out["providers"]);
        found=FamilyChangedLocked();
        for (const auto& member:state.members) {
            if (member.hidden) continue;
            auto row=ToJson(member);
            auto* actor=member.actor ? RE::TESForm::LookupByID<RE::Actor>(member.actor) : nullptr;
            row["missingActor"]=member.actor!=0 && !actor;
            row["actorInfo"]=actor ? ActorInfo(actor) : Json(nullptr);
            auto* parent=member.otherParent ? RE::TESForm::LookupByID<RE::Actor>(member.otherParent) : nullptr;
            row["otherParentName"]=parent ? Name(parent) : member.otherParent ? "Unavailable parent" : "Unspecified";
            row["otherParentInfo"]=parent ? ActorInfo(parent) : Json(nullptr);
            out["members"].push_back(std::move(row));
        }
        if (!quiet) logger::info("DovahHub: family snapshot {} members, {} source status entries",out["members"].size(),out["providers"].size());
        }
        if (found) TellModules("found");
        return out;
    }
    nlohmann::json Search(std::string_view query)
    {
        const std::lock_guard lock{mutex};
        Json out={{"query",query},{"epoch",epoch},{"candidates",Json::array()},{"more",false}};
        auto* player=RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded() || query.size()<2 || query.size()>160) return out;
        if (!candidates) {
            candidates.emplace();
            const auto& [map,mapLock]=RE::TESForm::GetAllForms();
            const RE::BSReadLockGuard guard{mapLock};
            if (map) for (const auto& entry:*map) if (entry.second && entry.second->GetFormType()==RE::FormType::ActorCharacter) candidates->insert(entry.first);
        }
        if (auto* lists=RE::ProcessLists::GetSingleton()) lists->ForAllActors([&](RE::Actor* actor) {
            if (actor) candidates->insert(actor->GetFormID()); return RE::BSContainer::ForEachResult::kContinue;
        });
        const auto needle=Lower(query);
        std::vector<RE::Actor*> matches;
        for (const auto id:*candidates) {
            auto* actor=RE::TESForm::LookupByID<RE::Actor>(id);
            if (!actor || actor==player || actor->IsDeleted() || (actor->IsDisabled() && !actor->IsDead())) continue;
            const char* name=PersonName(actor);
            if (name && *name && Lower(name).find(needle)!=std::string::npos) matches.push_back(actor);
        }
        std::ranges::sort(matches,[](RE::Actor* a,RE::Actor* b) { return Name(a)==Name(b) ? a->GetFormID()<b->GetFormID() : Name(a)<Name(b); });
        out["more"]=matches.size()>60;
        for (std::size_t i=0;i<std::min<std::size_t>(60,matches.size());++i) out["candidates"].push_back(ActorInfo(matches[i]));
        return out;
    }
    // The page's edit; modules hear about it once the lock is released (DHUB-79).
    std::string ChangeLocked(std::string_view payload);
    std::string Change(std::string_view payload)
    {
        auto result=ChangeLocked(payload);
        bool changed=false;
        if (result.empty()) {
            const std::lock_guard lock{mutex};
            changed=FamilyChangedLocked();
        }
        if (changed) TellModules("edit");
        return result;
    }
    std::string ChangeLocked(std::string_view payload)
    {
        const std::lock_guard lock{mutex};
        auto* player=RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded()) return "Load a save before editing your family.";
        if (payload.size()>8192) return "Family request is too large.";
        try {
            const auto data=Json::parse(payload);
            if (!data.contains("epoch") || !data["epoch"].is_number_unsigned() || data["epoch"].get<std::uint64_t>()!=epoch) return "The loaded save changed. Refresh Family before editing.";
            const auto action=DovahHub::JsonRead::Value(data, "action","");
            Member member;
            if (!FromJson(data,member)) return "Invalid family member details.";
            auto found=std::ranges::find(state.members,member.id,&Member::id);
            if (action=="remove") {
                if (found==state.members.end()) return "Family member not found.";
                found->hidden=true; found->edited=true; return {};
            }
            if (action!="save") return "Unknown family action.";
            if (member.actor==player->GetFormID() || member.otherParent==player->GetFormID()) return "The player is already represented by the centre card.";
            if (member.actor && !RE::TESForm::LookupByID<RE::Actor>(member.actor)) return "That NPC reference is no longer available.";
            if (member.otherParent && !RE::TESForm::LookupByID<RE::Actor>(member.otherParent)) return "That other-parent reference is no longer available.";
            if (found!=state.members.end()) { member.source=found->source; member.sourceKey=found->sourceKey; }
            else { member.source="Manual"; member.sourceKey.clear(); }
            member.hidden=false; member.edited=true;
            const auto mergeId=DovahHub::JsonRead::Value(data, "mergeId",0u);
            return mergeId ? Merge(state,std::move(member),mergeId) : Put(state,std::move(member));
        } catch (const std::exception&) { return "Invalid family request."; }
    }
    void Save(SKSE::SerializationInterface* serialization)
    {
        const std::lock_guard lock{mutex};
        const auto text=Encode(state);
        if (text.size()>kMaxBytes || !serialization->OpenRecord(kRecord,kVersion) || !serialization->WriteRecordData(text.data(),static_cast<std::uint32_t>(text.size()))) {
            logger::error("DovahHub: family co-save write failed"); return;
        }
        logger::info("DovahHub: family co-save saved {} records",state.members.size());
    }
    void Load(SKSE::SerializationInterface* serialization,std::uint32_t version,std::uint32_t length)
    {
        if (version!=kVersion || length>kMaxBytes) { logger::warn("DovahHub: unsupported family co-save version/size"); return; }
        std::string text(length,'\0');
        if (serialization->ReadRecordData(text.data(),length)!=length) { logger::warn("DovahHub: truncated family co-save"); return; }
        State loaded;
        if (!Decode(text,loaded)) { logger::warn("DovahHub: invalid family co-save; starting empty"); return; }
        for (auto& m:loaded.members) {
            const auto resolve=[&](std::uint32_t& id) {
                if (!id) return;
                RE::FormID resolved=0;
                id=serialization->ResolveFormID(id,resolved) ? resolved : 0;
            };
            resolve(m.actor); resolve(m.otherParent);
            if (m.sourceKey.starts_with("actor:")) m.sourceKey=m.actor ? "actor:"+std::to_string(m.actor) : "unresolved:"+std::to_string(m.id);
        }
        const std::lock_guard lock{mutex}; state=std::move(loaded);
        logger::info("DovahHub: family co-save loaded {} records",state.members.size());
    }
    void Revert()
    {
        const std::lock_guard lock{mutex}; state={}; ++epoch; candidates.reset(); storageSearched=false; storageQuest=0; lastScan={};
    }

    std::string ApiJson()
    {
        auto* player=RE::PlayerCharacter::GetSingleton();
        if (!DovahHub::Core::SaveReady() || !player || !player->Is3DLoaded()) return R"({"error":"no save loaded"})";
        const std::lock_guard lock{mutex};
        const auto actor=[](std::uint32_t id) {
            ApiActor out;
            if (auto* found=id ? RE::TESForm::LookupByID<RE::Actor>(id) : nullptr) {
                out.key=DovahHub::ApiKey(DovahHub::Core::ActorKey(id));
                out.dead=found->IsDead();
            }
            return out;
        };
        return Family::ApiJson(state,actor).dump(-1,' ',false,Json::error_handler_t::replace);
    }

    void OnLoaded()
    {
        {
            const std::lock_guard lock{mutex};
            sentSignature=ApiSignature(state);
        }
        TellModules("load");
    }
}
