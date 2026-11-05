#undef NDEBUG
#include "PlayerOutfitState.h"
#include <cassert>
#include <iostream>
using namespace DovahHub::PlayerOutfits;
int main()
{
    Piece armor;armor.form=100;armor.name="Armor";armor.slots=4;
    Piece enchanted=armor;enchanted.enchantment=200;enchanted.health=1.5f;enchanted.name="Custom armor";
    Piece boots;boots.form=101;boots.name="Boots";boots.slots=8;
    assert(FindPiece(enchanted,{armor,enchanted})==1);
    assert(FindPiece(enchanted,{armor})==-1);
    auto unique=enchanted;unique.unique=42;unique.uniqueOwner=0x14;
    auto upgraded=unique;upgraded.health=2;upgraded.name="Renamed armor";
    assert(FindPiece(unique,{upgraded})==0);
    auto wrong=upgraded;wrong.uniqueOwner=0x15;
    assert(FindPiece(unique,{wrong})==-1);
    assert(FindPiece(unique,{upgraded,upgraded})==-2);
    upgraded.count=2;assert(FindPiece(unique,{upgraded})==-2);
    auto worn=armor;worn.worn=true;
    assert(FindPiece(armor,{armor,worn})==1);
    auto unresolved=armor;unresolved.unresolved=true;
    assert(FindPiece(unresolved,{armor})==-1);
    std::cout<<"PASS item-instance matching: enchantment, temper, name, UID upgrades, ambiguity and unresolved forms\n";
    auto plan=MakePlan({enchanted,boots},{worn,enchanted,boots});
    assert(plan.error.empty() && plan.remove==std::vector<std::size_t>{0} && plan.equip==std::vector<std::size_t>({1,2}));
    assert(!MakePlan({armor,enchanted},{armor,enchanted}).error.empty());
    assert(!MakePlan({armor,armor},{armor}).error.empty());
    assert(!MakePlan({boots},{armor}).error.empty());
    worn.protectedPiece=true;
    assert(MakePlan({boots},{worn,boots}).error.starts_with("Cannot remove protected"));
    assert(MakePlan({worn,boots},{worn,boots}).error.empty());
    boots.blocked=true;assert(!MakePlan({boots},{boots}).error.empty());
    assert(!MakePlan({},{}).error.empty());
    std::cout<<"PASS plans: exact pieces, replaced armor, slot conflicts, duplicate choices, quest protection and blocked gear\n";
    State state;Preset preset;preset.name="Adventuring";preset.pieces={unique};
    assert(PutPreset(state,preset).empty() && state.presets.front().id==1 && state.nextId==2);
    preset.id=1;preset.name="Updated";assert(PutPreset(state,preset).empty() && state.presets.size()==1);
    preset.id=2;assert(!PutPreset(state,preset).empty());
    preset.id=0;preset.name="";assert(!PutPreset(state,preset).empty());
    State loaded;assert(Decode(Encode(state),loaded));
    assert(loaded.presets.size()==1 && Matches(unique,loaded.presets[0].pieces[0]));
    assert(!loaded.presets[0].pieces[0].worn && loaded.presets[0].pieces[0].slots==0);
    auto data=nlohmann::json::parse(Encode(state));
    const auto stable=Encode(loaded);
    assert(!Decode("not json",loaded) && Encode(loaded)==stable);
    auto invalid=data;invalid["presets"][0]["pieces"][0]["unique"]=65536u;assert(!Decode(invalid.dump(),loaded));
    invalid=data;invalid["presets"].push_back(invalid["presets"][0]);assert(!Decode(invalid.dump(),loaded));
    invalid=data;invalid["nextId"]=1u;assert(!Decode(invalid.dump(),loaded));
    invalid=data;invalid["presets"][0]["pieces"][0]["form"]=0u;assert(!Decode(invalid.dump(),loaded));
    invalid["presets"][0]["pieces"][0]["unresolved"]=true;assert(Decode(invalid.dump(),loaded));
    assert(FindPiece(loaded.presets[0].pieces[0],{unique})==-1);
    invalid=data;invalid["presets"][0]["pieces"][0]["health"]=-1;assert(!Decode(invalid.dump(),loaded));
    invalid=data;invalid["presets"][0]["id"]=4294967296ull;assert(!Decode(invalid.dump(),loaded));
    invalid=data;invalid["presets"][0]["pieces"]=nlohmann::json::array();assert(!Decode(invalid.dump(),loaded));
    for(std::size_t i=1;i<kMaxPresets;++i){preset.name="Outfit";assert(PutPreset(state,preset).empty());}
    assert(!PutPreset(state,preset).empty());
    assert(Decode(Encode(State{}),loaded) && loaded.presets.empty());
    std::cout<<"PASS co-save roundtrip, stable preset IDs, bounds, atomic rejection and independent character reset\n";
    // Automatic outfits.
    {
        boots.blocked=false;
        auto quest=armor;quest.worn=true;quest.protectedPiece=true;quest.form=300;quest.slots=16;quest.name="Quest amulet";
        const auto keep=MakePlan({boots},{quest,boots},true);
        assert(keep.error.empty() && keep.remove.empty() && keep.equip==std::vector<std::size_t>{1});
        State a;Preset home;home.name="Home";home.pieces={boots};
        assert(PutPreset(a,home).empty());Preset gear;gear.name="Armour";gear.pieces={armor};assert(PutPreset(a,gear).empty());
        const auto homeId=a.presets[0].id,gearId=a.presets[1].id;
        assert(AutoPreset(a,0)==0 && AutoPreset(a,2)==0);                       // nothing chosen
        a.automatic.slots={0,0,homeId,0};
        assert(AutoPreset(a,2)==homeId && AutoPreset(a,1)==0 && AutoPreset(a,3)==0); // others: same as Everyday (what you had on)
        a.automatic.slots[0]=gearId;
        assert(AutoPreset(a,1)==gearId && AutoPreset(a,0)==gearId && AutoPreset(a,2)==homeId);
        a.automatic.slots[2]=999;assert(AutoPreset(a,2)==gearId);                  // a deleted outfit falls back to Everyday
        a.automatic.slots[2]=homeId;a.automatic.enabled=true;a.automatic.wearing=true;a.automatic.remembered={armor,boots};
        State b;assert(Decode(Encode(a),b));
        assert(b.automatic.enabled && b.automatic.wearing && b.automatic.slots==a.automatic.slots && b.automatic.remembered.size()==2 && Matches(armor,b.automatic.remembered[0]));
        auto old=nlohmann::json::parse(Encode(a));old.erase("auto");
        assert(Decode(old.dump(),b) && !b.automatic.enabled && b.automatic.remembered.empty());  // older saves have no auto block
        auto bad=nlohmann::json::parse(Encode(a));bad["auto"]["slots"]=nlohmann::json::array({1,2});assert(!Decode(bad.dump(),b));
        bad=nlohmann::json::parse(Encode(a));bad["auto"]["remembered"][0]["form"]=0u;assert(!Decode(bad.dump(),b));
        std::cout<<"PASS automatic outfits: quest pieces kept on, Everyday fallback, deleted outfits, co-save roundtrip, older saves\n";
    }
    {
        AutomaticProgress progress;
        assert(progress.Needs(1,10) && progress.status==AutomaticStatus::Idle);
        progress.Request(1,10);
        assert(progress.status==AutomaticStatus::Pending && progress.Needs(1,10));
        progress.BeginAttempt(); assert(progress.status==AutomaticStatus::Applying && progress.attempts==1);
        progress.Verify(); assert(progress.status==AutomaticStatus::Verifying);
        progress.Succeed(); assert(progress.status==AutomaticStatus::Succeeded && !progress.Needs(1,10));
        std::cout<<"PASS successful automatic outfit commits only after verification\n";

        State runtime; runtime.automatic.wearing=false; runtime.automatic.remembered={armor};
        auto missing=MakePlan({boots},{armor},true);
        assert(!missing.error.empty()); progress.Request(2,11); progress.Fail();
        assert(progress.status==AutomaticStatus::Failed && progress.Needs(2,11) && !runtime.automatic.wearing);
        std::cout<<"PASS failed and missing equipment plans leave wearing state unchanged\n";

        auto ordinaryWorn=armor;ordinaryWorn.worn=true;ordinaryWorn.protectedPiece=false;
        auto partial=MakePlan({boots},{ordinaryWorn,boots},true);
        assert(partial.error.empty() && !partial.remove.empty() && !partial.equip.empty());
        progress.Request(2,12); progress.BeginAttempt(); progress.Verify();
        assert(progress.status==AutomaticStatus::Verifying && progress.Needs(2,12));
        std::cout<<"PASS partial equipment remains pending until the next inventory verification\n";

        progress.Request(2,13); progress.BeginAttempt(); progress.Fail();
        assert(progress.CanRetry(3));
        progress.Request(2,13); progress.BeginAttempt(); progress.Succeed();
        assert(progress.status==AutomaticStatus::Succeeded && !progress.Needs(2,13));
        std::cout<<"PASS temporary failure can retry once and commit after success\n";

        progress.Request(3,14); progress.BeginAttempt(); progress.Fail();
        progress.Request(3,14); progress.BeginAttempt(); progress.Fail();
        progress.Request(3,14); progress.BeginAttempt(); progress.Fail();
        assert(progress.attempts==3 && !progress.CanRetry(3) && progress.status==AutomaticStatus::Failed);
        std::cout<<"PASS automatic retries are bounded\n";

        progress.Request(1,15); progress.BeginAttempt(); progress.Cancel();
        assert(progress.status==AutomaticStatus::Cancelled && progress.Needs(1,15));
        progress.Disable(); assert(progress.status==AutomaticStatus::Cancelled && progress.desiredSituation==-1);
        progress.Request(1,16); progress.BeginAttempt(); progress.Cancel();
        assert(progress.status==AutomaticStatus::Cancelled);
        std::cout<<"PASS save/settings cancellation and disabling do not commit stale operations\n";

        auto manualChange=armor;manualChange.worn=true;manualChange.protectedPiece=true;
        assert(MakePlan({boots},{manualChange,boots},true).remove.empty());
        assert(!MakePlan({armor},{boots},true).error.empty());
        auto restore=MakePlan({armor},{boots,armor},true);
        assert(restore.error.empty() && !restore.equip.empty());
        auto currentlyWorn=armor;currentlyWorn.worn=true;
        auto matching=MakePlan({armor},{currentlyWorn},true);
        assert(matching.error.empty() && matching.remove.empty() && matching.equip.empty());
        std::cout<<"PASS manual changes, original restoration and already-matching outfits are re-planned from current inventory\n";

        progress.Request(1,20); progress.BeginAttempt(); progress.Fail();
        const auto attempts=progress.attempts; progress.Request(1,20); assert(progress.attempts==attempts);
        progress.Request(2,20); assert(progress.attempts==0 && progress.desiredSituation==2);
        auto inventoryChanged=MakePlan({armor},{boots},true);
        assert(!inventoryChanged.error.empty());
        std::cout<<"PASS repeated and rapid situation updates, plus inventory changes between steps, do not reuse stale success\n";
        progress.Request(2,21);progress.BeginAttempt();progress.Succeed();
        assert(!progress.Needs(2,21)); // a manual change after success stays untouched
        progress.Request(3,21);progress.BeginAttempt();progress.Fail();
        assert(progress.Needs(2,21)); // a partial Bed failure can have removed Home pieces
        progress.Request(2,21);progress.BeginAttempt();progress.Succeed();
        progress.Request(3,21);progress.BeginAttempt();progress.Cancel();
        assert(progress.Needs(2,21));
        std::cout<<"PASS returning Home after a failed or cancelled Bed change rechecks equipment\n";
    }
}
