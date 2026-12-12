#include "pch.h"
#include "GameThread.h"
#include "PlayerOutfits.h"
#include "UiText.h"
#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <memory>
#include <mutex>

namespace DovahHub::PlayerOutfits
{
    namespace
    {
        using Json=nlohmann::json;
        State state;
        std::mutex mutex;
        std::mutex opMutex;
        std::atomic<std::uint64_t> epoch{1};
        std::atomic<std::uint64_t> autoSettings{0};
        std::atomic_bool working{false};
        std::atomic<std::uint64_t> inventoryVersion{0}, appearanceRevision{0};
        std::vector<Piece> lastInventory; // identities only, never ExtraDataList pointers
        constexpr std::uint32_t kMaxBytes=1024*1024;
        struct Carried {Piece piece;RE::TESBoundObject* object=nullptr;RE::ExtraDataList* extra=nullptr;};
        struct Inventory
        {
            RE::TESObjectREFR::InventoryItemMap entries; // retain wrappers through the single engine call
            std::vector<Carried> carried;
            std::vector<Piece> pieces;
        };
        Inventory ReadInventory(RE::PlayerCharacter* player)
        {
            Inventory out;out.entries=player->GetInventory([](RE::TESBoundObject& o){return o.IsArmor();});
            for(auto& [object,entry]:out.entries) {
                auto* armor=object ? object->As<RE::TESObjectARMO>() : nullptr;
                if(!armor || entry.first<=0 || !entry.second)continue;
                const auto add=[&](RE::ExtraDataList* extra,int count) {
                    Piece p;p.form=object->GetFormID();p.slots=armor->GetSlotMask().underlying();p.count=count;
                    p.protectedPiece=entry.second->IsQuestObject();
                    const char* name=extra ? extra->GetDisplayName(object) : object->GetName();p.name=name ? name : "Armor";
                    if(p.name.size()>512)p.name.resize(512);
                    if(extra) {
                        p.worn=extra->HasType(RE::ExtraDataType::kWorn) || extra->HasType(RE::ExtraDataType::kWornLeft);
                        p.blocked=extra->HasType(RE::ExtraDataType::kCannotWear);
                        if(auto* enchant=extra->GetByType<RE::ExtraEnchantment>()) {
                            p.enchantment=enchant->enchantment ? enchant->enchantment->GetFormID() : 0;
                            p.blocked|=enchant->removeOnUnequip; // temporary scripted gear is not a preset source
                            p.protectedPiece|=enchant->removeOnUnequip;
                        }
                        if(auto* health=extra->GetByType<RE::ExtraHealth>())p.health=health->health;
                        if(auto* unique=extra->GetByType<RE::ExtraUniqueID>()){p.unique=unique->uniqueID;p.uniqueOwner=unique->baseID;}
                    }
                    if(!std::isfinite(p.health) || p.health<=0)p.blocked=true;
                    out.pieces.push_back(p);out.carried.push_back({std::move(p),object,extra});
                };
                std::int64_t listed=0;
                if(entry.second->extraLists)for(auto* extra:*entry.second->extraLists)if(extra) {
                    const int count=(std::max)(1,extra->GetCount());listed+=count;add(extra,count);
                }
                if(entry.first>listed)add(nullptr,static_cast<int>(entry.first-listed));
            }
            return out;
        }
        // Reading and saving outfits only needs the player loaded and the inventory free.
        // Equipping also waits for combat to end.
        RE::PlayerCharacter* Reader(BusyCheck busy)
        {
            auto* player=RE::PlayerCharacter::GetSingleton();
            return player && player->Is3DLoaded() && !player->IsDead() && !busy() ? player : nullptr;
        }
        RE::PlayerCharacter* Player(BusyCheck busy)
        {
            auto* player=Reader(busy);
            return player && !player->IsInCombat() ? player : nullptr;
        }
        enum class OperationKind : std::uint8_t { Manual, Automatic };
        struct Operation
        {
            std::uint64_t epoch;
            std::uint64_t settings=0;
            int situation=-1;
            OperationKind kind=OperationKind::Manual;
            bool targetWearing=false;
            std::vector<Piece> wanted;
            BusyCheck busy;
            Notify notify;
            int steps=0;
            std::string previous;
            bool keepProtected=false;
            bool cancelled=false;
            std::string done;
            std::uint32_t preset=0;  // the outfit it puts on, for kMsgOutfitChanged
            std::string presetName;
        };
        Worn lastWorn;  // under mutex
        constexpr std::uint32_t kAutomaticRetryLimit=3;
        AutomaticProgress automaticProgress;
        std::shared_ptr<Operation> activeOperation;
        std::uint64_t automaticFailureSituation=0, automaticFailureSettings=0, automaticFailureInventory=0;
        std::string automaticFailure;
        bool automaticFailureBlocked=false;
        bool automaticFailureKeySet=false;
        std::uint64_t InventorySignature(const std::vector<Piece>& pieces)
        {
            std::uint64_t hash=1469598103934665603ull;
            const auto mix=[&](std::uint64_t value){hash^=value;hash*=1099511628211ull;};
            for(const auto& piece:pieces) {
                mix(piece.form);mix(piece.enchantment);mix(piece.uniqueOwner);mix(piece.unique);mix(piece.slots);
                mix(std::bit_cast<std::uint32_t>(piece.health));mix(static_cast<std::uint32_t>(piece.count));
                mix(piece.worn);mix(piece.protectedPiece);mix(piece.blocked);
            }
            return hash;
        }
        void ResetAutomaticFailureKey(int situation,std::uint64_t settings,std::uint64_t inventory)
        {
            if(!automaticFailureKeySet || automaticFailureSituation!=static_cast<std::uint64_t>(situation) ||
               automaticFailureSettings!=settings || automaticFailureInventory!=inventory) {
                automaticFailureKeySet=true; automaticFailureSituation=static_cast<std::uint64_t>(situation);
                automaticFailureSettings=settings; automaticFailureInventory=inventory;
                automaticFailure.clear(); automaticFailureBlocked=false; automaticProgress.ResetAttempts();
            }
        }
        void InvalidateAutomaticSettings()
        {
            autoSettings.fetch_add(1);
            const std::lock_guard opLock{opMutex};
            if(activeOperation && activeOperation->kind==OperationKind::Automatic) activeOperation->cancelled=true;
        }
        void AnnounceAutomaticFailure(int situation,std::uint64_t settings,std::uint64_t inventory,const std::string& message,Notify notify)
        {
            {
                const std::lock_guard opLock{opMutex};
                ResetAutomaticFailureKey(situation,settings,inventory);
                automaticProgress.Fail(); automaticFailure=message; automaticFailureBlocked=true;
            }
            if(notify) notify(false,message);
        }
        void AutomaticSucceeded(int situation,std::uint64_t settings,bool wearing)
        {
            {
                const std::lock_guard opLock{opMutex};
                automaticProgress.Request(situation,settings);
            }
            {
                const std::lock_guard lock{mutex};
                state.automatic.wearing=wearing;
                if(!wearing) state.automatic.remembered.clear();
            }
            const std::lock_guard opLock{opMutex};
            automaticProgress.Succeed(); automaticFailure.clear(); automaticFailureBlocked=false;
        }
        void Complete(const std::shared_ptr<Operation>& op,bool ok,bool retryable,const std::string& message)
        {
            {
                const std::lock_guard opLock{opMutex};
                if(activeOperation.get()==op.get()) {
                    working=false;
                    activeOperation.reset();
                }
            }
            if(ok){const std::lock_guard lock{mutex};lastWorn={op->preset,op->presetName,op->kind==OperationKind::Automatic};}
            if(op->kind==OperationKind::Automatic) {
                if(ok) {
                    {
                        const std::lock_guard lock{mutex};
                        state.automatic.wearing=op->targetWearing;
                        if(!op->targetWearing) state.automatic.remembered.clear();
                    }
                    {
                        const std::lock_guard opLock{opMutex};
                        automaticProgress.Succeed(); automaticFailure.clear(); automaticFailureBlocked=false;
                    }
                    if(op->notify) op->notify(true,op->done);
                } else if(retryable) {
                    bool notifyFail = false;
                    {
                        const std::lock_guard opLock{opMutex};
                        automaticProgress.Fail();
                        if(!automaticProgress.CanRetry(kAutomaticRetryLimit)) {
                            automaticFailure=message; automaticFailureBlocked=true;
                            notifyFail = true;
                        }
                    }
                    if(notifyFail && op->notify) op->notify(false,message);
                } else {
                    {
                        const std::lock_guard opLock{opMutex};
                        automaticProgress.Fail(); automaticFailure=message; automaticFailureBlocked=true;
                    }
                    if(op->notify) op->notify(false,message);
                }
                return;
            }
            if(op->notify) op->notify(ok,ok && !op->done.empty() ? op->done : message);
        }
        void Step(const std::shared_ptr<Operation>& op)
        {
            if(op->epoch!=epoch.load() || op->cancelled ||
               (op->kind==OperationKind::Automatic && op->settings!=autoSettings.load())) {
                const std::lock_guard opLock{opMutex};
                if(activeOperation.get()==op.get()) {
                    working=false;
                    activeOperation.reset();
                    if(op->kind==OperationKind::Automatic) automaticProgress.Cancel();
                }
                return;
            }
            auto* player=Player(op->busy);auto* manager=RE::ActorEquipManager::GetSingleton();
            if(!player || !manager){
                Complete(op,false,op->kind==OperationKind::Automatic,"Outfit stopped: player or inventory is busy. Check your equipment.");
                return;
            }
            auto inventory=ReadInventory(player);
            const auto plan=MakePlan(op->wanted,inventory.pieces,op->keepProtected);
            if(!plan.error.empty()){Complete(op,false,false,DovahHub::Ui("{0} Check your equipment.",plan.error));return;}
            if(plan.remove.empty() && plan.equip.empty()){
                Complete(op,true,false,"Player outfit equipped. Save your game to keep your presets.");
                return;
            }
            const bool remove=!plan.remove.empty();
            const auto index=remove ? plan.remove.front() : plan.equip.front();
            const auto& item=inventory.carried[index];
            const std::string signature=std::string(remove ? "remove:" : "equip:")+PieceJson(item.piece).dump(-1,' ',false,Json::error_handler_t::replace);
            if(++op->steps>static_cast<int>(kMaxPieces*2+1) || signature==op->previous) {
                Complete(op,false,op->kind==OperationKind::Automatic,"The game refused an equipment change. Check your equipment; no items were created.");
                return;
            }
            op->previous=signature;
            logger::info("DovahHub: player outfit {} {:08X} '{}'",remove ? "unequip" : "equip",item.piece.form,item.piece.name);
            if(remove)manager->UnequipObject(player,item.object,item.extra,1,nullptr,false,false,false,true);
            else manager->EquipObject(player,item.object,item.extra,1,nullptr,false,false,false,true);
            ++appearanceRevision;
            if(op->kind==OperationKind::Automatic) automaticProgress.Verify();
            // Fresh inventory on the next step: no raw extra-data pointers cross a mutation. A frame later, so
            // the pieces don't all change in one pass of the game's task queue.
            DovahHub::GameThread::After(DovahHub::GameThread::kFrame,[op](){Step(op);});
        }
    }
    void Tick(int situation,BusyCheck busy,Notify announce)
    {
        if(situation<0 || situation>3) return;
        if(working.load()) {
            if(activeOperation && activeOperation->kind==OperationKind::Automatic && activeOperation->situation!=situation) activeOperation->cancelled=true;
            return;
        }
        const auto settings=autoSettings.load();
        State snapshot;
        {
            const std::lock_guard lock{mutex};
            if(!state.automatic.enabled){automaticProgress.Disable();return;}
            // Only when the situation or the chosen outfits change, so gear you swap by hand stays on.
            if(!automaticProgress.Needs(situation,settings)) return;
            snapshot=state;
        }
        auto* player=Player(busy);
        if(!player || player->AsActorState()->IsWeaponDrawn()) return;  // try again next tick
        const auto id=AutoPreset(snapshot,situation);
        static int loggedSituation=-1;
        static std::uint64_t loggedSettings=UINT64_MAX;
        if(loggedSituation!=situation || loggedSettings!=settings) {
            logger::info("DovahHub: player automatic outfits: situation {}, preset {}, enabled true",situation,id);
            loggedSituation=situation;loggedSettings=settings;
        }
        const bool situational=situation>0 && id && id!=snapshot.automatic.slots[0];
        automaticProgress.Request(situation,settings);
        std::vector<Piece> wanted;std::string name;
        if(id) {
            const auto it=std::find_if(snapshot.presets.begin(),snapshot.presets.end(),[&](const Preset& p){return p.id==id;});
            wanted=it->pieces;name=it->name;
        }
        auto inventory=ReadInventory(player);
        if(!id) {
            // Everyday is what you had on: put it back if a situational outfit took its place.
            if(snapshot.automatic.remembered.empty()) {AutomaticSucceeded(situation,settings,false);return;}
            wanted=snapshot.automatic.remembered;name="what you had on";
        } else if(situational && !snapshot.automatic.wearing && !snapshot.automatic.slots[0]) {
            // The first change away from what you had on: remember it (not quest or scripted pieces, which stay on).
            std::vector<Piece> worn;
            for(const auto& piece:inventory.pieces)if(piece.worn && !piece.blocked && !piece.protectedPiece)worn.push_back(piece);
            const std::lock_guard lock{mutex};
            if(!state.automatic.wearing && state.automatic.remembered.empty()) state.automatic.remembered=std::move(worn);
        }
        const auto inventorySignature=InventorySignature(inventory.pieces);
        {
            const std::lock_guard opLock{opMutex};
            ResetAutomaticFailureKey(situation,settings,inventorySignature);
            if(automaticFailureBlocked) return;
        }
        const auto plan=MakePlan(wanted,inventory.pieces,true);
        if(!plan.error.empty()) {
            logger::info("DovahHub: player outfit (automatic) for {} not changed: {}",situation,plan.error);
            AnnounceAutomaticFailure(situation,settings,inventorySignature,DovahHub::Ui("DovahHub: couldn't change into {0}. {1}",name,plan.error),announce);
            return;
        }
        if(plan.remove.empty() && plan.equip.empty()){AutomaticSucceeded(situation,settings,situational);return;}
        {
            const std::lock_guard opLock{opMutex};
            if(!automaticProgress.CanRetry(kAutomaticRetryLimit)) return;
        }
        logger::info("DovahHub: player outfit (automatic): situation {} -> {}",situation,name);
        auto op=std::make_shared<Operation>();op->epoch=Epoch();op->settings=settings;op->situation=situation;
        op->kind=OperationKind::Automatic;op->targetWearing=situational;op->wanted=std::move(wanted);op->busy=busy;op->notify=announce;
        op->keepProtected=true;op->done=DovahHub::Ui("Changed into {0}.",name);op->preset=id;op->presetName=name;
        {
            const std::lock_guard opLock{opMutex};
            working=true;automaticProgress.BeginAttempt();activeOperation=op;
        }
        DovahHub::GameThread::Defer([op](){Step(op);});
    }
    std::uint64_t Epoch(){return epoch.load();}
    Worn LastWorn(){const std::lock_guard lock{mutex};return lastWorn;}
    Json Presets()
    {
        const std::lock_guard lock{mutex};
        Json out={{"outfits",Json::array()},{"automatic",state.automatic.enabled},{"slots",state.automatic.slots}};
        for(const auto& preset:state.presets)out["outfits"].push_back({{"id",preset.id},{"name",preset.name}});
        return out;
    }
    std::uint32_t PresetIdByName(std::string_view name)
    {
        const auto same=[](std::string_view a,std::string_view b){
            return a.size()==b.size() && std::equal(a.begin(),a.end(),b.begin(),[](char x,char y){return std::tolower(static_cast<unsigned char>(x))==std::tolower(static_cast<unsigned char>(y));});
        };
        const std::lock_guard lock{mutex};
        for(const auto& preset:state.presets)if(same(preset.name,name))return preset.id;
        return 0;
    }
    std::uint64_t Revision(){return appearanceRevision.load();}
    Json Snapshot(BusyCheck busy)
    {
        auto* rawPlayer=RE::PlayerCharacter::GetSingleton();auto* player=Reader(busy);
        const bool loaded=rawPlayer && rawPlayer->Is3DLoaded() && !rawPlayer->IsDead(), lockBusy=busy(), inCombat=rawPlayer && rawPlayer->IsInCombat();
        if(!player) logger::info("DovahHub: player outfits unavailable (loaded {}, inventory lock busy {}, in combat {})",loaded,lockBusy,inCombat);
        Json out={{"available",player!=nullptr},{"inCombat",inCombat},{"reason",player ? "" : !loaded ? "loading" : "lock"},{"epoch",Epoch()},{"working",working.load()},{"inventoryVersion",++inventoryVersion},
            {"player",{{"name",rawPlayer && rawPlayer->GetName() ? rawPlayer->GetName() : "Player"},{"refId",rawPlayer ? rawPlayer->GetFormID() : 0},{"loaded",player!=nullptr}}},
            {"inventory",Json::array()},{"presets",Json::array()}};
        lastInventory.clear();
        if(player) {
            auto inventory=ReadInventory(player);
            if(inventory.pieces.size()>kMaxInventory){out["available"]=false;out["message"]="Too many armor instances to edit safely.";}
            else lastInventory=std::move(inventory.pieces);
        }
        for(std::size_t i=0;i<lastInventory.size();++i)out["inventory"].push_back({{"token",i},{"name",lastInventory[i].name},{"worn",lastInventory[i].worn},{"blocked",lastInventory[i].blocked}});
        const std::lock_guard lock{mutex};
        for(const auto& preset:state.presets) {
            Json row={{"id",preset.id},{"name",preset.name},{"pieces",Json::array()}};
            for(const auto& piece:preset.pieces){const auto index=FindPiece(piece,lastInventory);row["pieces"].push_back({{"name",piece.name},{"token",index},{"available",index>=0}});}
            out["presets"].push_back(std::move(row));
        }
        out["auto"]={{"enabled",state.automatic.enabled},{"slots",state.automatic.slots},{"remembered",state.automatic.remembered.size()},{"wearing",state.automatic.wearing}};
        {
            const std::lock_guard opLock{opMutex};
            out["auto"]["message"]=automaticFailureBlocked ? DovahHub::Ui("Last attempt: {0}",automaticFailure) :
                rawPlayer && rawPlayer->AsActorState()->IsWeaponDrawn() ? "Sheathe your weapon before changing outfits." : "";
        }
        return out;
    }
    void Change(std::string_view payload,BusyCheck busy,Notify notify)
    {
        try {
            const auto request=Json::parse(payload);
            if(!request.is_object() || !request.at("epoch").is_number_unsigned() || request.at("epoch").get<std::uint64_t>()!=Epoch()){notify(false,"This wardrobe belongs to another save. Refresh it.");return;}
            const auto action=request.at("action").get<std::string>();
            if(working && action!="auto"){notify(false,"An outfit change is already running.");return;}
            auto* player=action=="auto" ? RE::PlayerCharacter::GetSingleton() : Reader(busy);
            if(action!="auto" && !player){notify(false,"Load a save, or wait a moment for the inventory to finish.");return;}
            if(action=="equip" && player->IsInCombat()){notify(false,"Leave combat to change outfits.");return;}
            if(request.contains("id") && (!request["id"].is_number_unsigned() || request["id"].get<std::uint64_t>()>UINT32_MAX))throw std::runtime_error("invalid id");
            const auto id=request.value("id",0u);
            if(action=="equip") {
                Preset preset;
                {const std::lock_guard lock{mutex};const auto it=std::find_if(state.presets.begin(),state.presets.end(),[&](const auto& p){return p.id==id;});
                    if(it!=state.presets.end())preset=*it;}
                if(!preset.id){notify(false,"That player outfit no longer exists.");return;}
                auto inventory=ReadInventory(player);const auto plan=MakePlan(preset.pieces,inventory.pieces);
                if(!plan.error.empty()){notify(false,DovahHub::Ui("{0} Nothing was changed.",plan.error));return;}
                auto op=std::make_shared<Operation>();op->epoch=Epoch();op->preset=preset.id;op->presetName=preset.name;op->wanted=std::move(preset.pieces);op->busy=busy;op->notify=notify;
                {
                    const std::lock_guard opLock{opMutex};
                    working=true;activeOperation=op;
                }
                DovahHub::GameThread::Defer([op](){Step(op);});return;
            }
            std::string error;
            if(action=="auto") {
                const auto& slots=request.at("slots");
                if(!request.at("enabled").is_boolean() || !slots.is_array() || slots.size()!=4) throw std::runtime_error("invalid auto");
                Auto next;
                {
                    const std::lock_guard lock{mutex};next=state.automatic;next.enabled=request.at("enabled");
                    for(std::size_t i=0;i<4;++i) {
                        if(!slots[i].is_number_unsigned() || slots[i].get<std::uint64_t>()>UINT32_MAX) throw std::runtime_error("invalid slot");
                        const auto wanted=slots[i].get<std::uint32_t>();
                        if(wanted && std::none_of(state.presets.begin(),state.presets.end(),[&](const auto& p){return p.id==wanted;})){notify(false,"That player outfit no longer exists.");return;}
                        next.slots[i]=wanted;
                    }
                    state.automatic=std::move(next);
                    logger::info("DovahHub: player automatic outfits configured: enabled {}, Everyday {}, Town {}, Home {}, Bed {}",
                        state.automatic.enabled,state.automatic.slots[0],state.automatic.slots[1],state.automatic.slots[2],state.automatic.slots[3]);
                }
                InvalidateAutomaticSettings();
                notify(true,request.at("enabled").get<bool>() ? "Automatic outfits are on: they change when you close DovahHub and as you move about." : "Automatic outfits are off.");
                return;
            }
            if(action=="remove") {
                const std::lock_guard lock{mutex};std::erase_if(state.presets,[&](const auto& p){return p.id==id;});
                for(auto& slot:state.automatic.slots)if(slot==id)slot=0;
                InvalidateAutomaticSettings();
            } else if(action=="save" || action=="capture") {
                Preset preset;preset.id=id;preset.name=request.at("name").get<std::string>();
                auto inventory=ReadInventory(player);
                if(action=="capture") {for(const auto& item:inventory.pieces)if(item.worn)preset.pieces.push_back(item);}
                else {
                    if(!request.at("inventoryVersion").is_number_unsigned() || request.at("inventoryVersion").get<std::uint64_t>()!=inventoryVersion.load()){notify(false,"Inventory choices changed. Refresh and choose again.");return;}
                    const auto& tokens=request.at("tokens");if(!tokens.is_array() || tokens.size()>kMaxPieces)throw std::runtime_error("invalid tokens");
                    for(const auto& token:tokens){if(!token.is_number_unsigned())throw std::runtime_error("invalid token");const auto i=token.get<std::size_t>();if(i>=lastInventory.size())throw std::runtime_error("invalid token");
                        const auto found=FindPiece(lastInventory[i],inventory.pieces);if(found<0){notify(false,"A selected piece changed or left your inventory. Refresh.");return;}
                        preset.pieces.push_back(inventory.pieces[static_cast<std::size_t>(found)]);}
                }
                const auto plan=MakePlan(preset.pieces,inventory.pieces,true);
                // Saving doesn't strip protected equipment, but reject invalid/overlapping selected pieces.
                if(!plan.error.empty()){notify(false,plan.error);return;}
                const std::lock_guard lock{mutex};error=PutPreset(state,std::move(preset));
            } else {notify(false,"Unknown player outfit action.");return;}
            notify(error.empty(),error.empty() ? "Player outfit saved for this character. Save your game to keep it." : error);
        } catch(const std::exception&){notify(false,"Invalid player outfit request.");}
    }
    void Save(SKSE::SerializationInterface* s)
    {
        try {
            std::string text;
            {
                const std::lock_guard lock{mutex};
                text=Encode(state);
            }
            if(text.size()>kMaxBytes || !s->OpenRecord(kRecord,1) || !s->WriteRecordData(text.data(),static_cast<std::uint32_t>(text.size())))logger::error("DovahHub: player outfit co-save write failed");
        } catch(const std::exception& e) {
            logger::error("DovahHub: player outfit co-save encode failed: {}", e.what());
        }
    }
    void Load(SKSE::SerializationInterface* s,std::uint32_t version,std::uint32_t length)
    {
        if(version!=1 || length>kMaxBytes)return;
        std::string text(length,'\0');State loaded;
        if(s->ReadRecordData(text.data(),length)!=length || !Decode(text,loaded)){logger::warn("DovahHub: invalid player outfit co-save");return;}
        const auto fix=[&](Piece& x) {
            if(x.unresolved)return;
            const auto resolve=[&](std::uint32_t& id){if(!id)return;RE::FormID remapped=0;if(s->ResolveFormID(id,remapped))id=remapped;else{x.unresolved=true;id=0;}};
            resolve(x.form);resolve(x.enchantment);resolve(x.uniqueOwner);
        };
        for(auto& p:loaded.presets)for(auto& x:p.pieces)fix(x);
        for(auto& x:loaded.automatic.remembered)fix(x);
        {
            const std::lock_guard lock{mutex};state=std::move(loaded);
            logger::info("DovahHub: player outfits loaded: {} preset(s), automatic {}, Everyday {}, Town {}, Home {}, Bed {}",
                state.presets.size(),state.automatic.enabled,state.automatic.slots[0],state.automatic.slots[1],state.automatic.slots[2],state.automatic.slots[3]);
        }
        epoch.fetch_add(1);
        autoSettings.fetch_add(1);
        const std::lock_guard opLock{opMutex};
        working=false;
        if(activeOperation) activeOperation->cancelled=true;
        activeOperation.reset();
        automaticProgress.Cancel(); automaticFailure.clear(); automaticFailureBlocked=false; automaticFailureKeySet=false;
    }
    void Revert()
    {
        {
            const std::lock_guard lock{mutex};state={};lastWorn={};
        }
        epoch.fetch_add(1);
        inventoryVersion.fetch_add(1); appearanceRevision.fetch_add(1); autoSettings.fetch_add(1);
        const std::lock_guard opLock{opMutex};
        working=false;
        if(activeOperation) activeOperation->cancelled=true;
        activeOperation.reset();
        automaticProgress.Cancel(); automaticFailure.clear(); automaticFailureBlocked=false; automaticFailureKeySet=false;
    }
}
