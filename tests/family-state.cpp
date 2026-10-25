#include "FamilyState.h"
#include <cassert>
#include <iostream>

using DovahHub::Family::Decode;
using DovahHub::Family::Encode;
using DovahHub::Family::Import;
using DovahHub::Family::Member;
using DovahHub::Family::Merge;
using DovahHub::Family::Put;
using DovahHub::Family::ReadReloadedStage;
using DovahHub::Family::State;
using Json = nlohmann::json;

namespace
{
    Member Child(const char* name, std::uint32_t actor, const char* parentage, bool adopted,
                 const char* source, const char* sourceKey)
    {
        Member member;
        member.name=name;
        member.actor=actor;
        member.parentage=parentage;
        member.adopted=adopted;
        member.source=source;
        member.sourceKey=sourceKey;
        member.stage="child";
        return member;
    }
}

int main()
{
    Member status;
    assert(ReadReloadedStage(0,status) && status.stage=="child" && status.parentage=="unspecified" && !status.adopted);
    assert(ReadReloadedStage(1,status) && status.stage=="training" && status.parentage=="unspecified" && !status.adopted);
    assert(ReadReloadedStage(2,status) && status.stage=="adult" && status.parentage=="unspecified" && !status.adopted);
    assert(ReadReloadedStage(3,status) && status.stage=="child" && status.parentage=="unspecified" && !status.adopted);
    status.parentage="biological"; status.adopted=true;
    assert(ReadReloadedStage(1,status) && status.parentage=="biological" && status.adopted);
    assert(!ReadReloadedStage(4,status) && !ReadReloadedStage(-1,status));
    std::cout << "PASS lifecycle status does not invent or erase relationship data\n";

    State imported;
    auto biological=Child("Biological child",100,"biological",false,"Verified provider","provider:bio");
    Import(imported,biological);
    assert(imported.members.size()==1 && imported.members[0].parentage=="biological" && !imported.members[0].adopted);
    auto adopted=Child("Adopted child",101,"adopted",false,"Hearthfire","actor:101");
    Import(imported,adopted);
    assert(imported.members.size()==2 && imported.members[1].parentage=="adopted" && imported.members[1].adopted);
    auto unknown=Child("Unknown child",0,"unspecified",false,"Fertility Mode Reloaded","fmr-child:Unknown child");
    Import(imported,unknown);
    assert(imported.members.size()==3 && imported.members[2].parentage=="unspecified" && !imported.members[2].adopted && imported.members[2].actor==0);
    unknown.parentage="adopted";
    unknown.adopted=true;
    Import(imported,unknown);
    assert(imported.members.size()==3 && imported.members[2].parentage=="unspecified" && !imported.members[2].adopted);
    std::cout << "PASS biological, adoptive and unknown parentage remain distinct\n";

    State corrected;
    auto household=Child("Correction",200,"adopted",true,"Hearthfire","actor:200");
    Import(corrected,household);
    auto manual=corrected.members[0];
    manual.parentage="biological";
    manual.adopted=false;
    manual.edited=true;
    assert(Put(corrected,manual).empty());
    assert(corrected.members[0].parentage=="biological" && !corrected.members[0].adopted);
    auto providerRefresh=household;
    providerRefresh.parentage="adopted";
    providerRefresh.adopted=true;
    Import(corrected,providerRefresh);
    assert(corrected.members[0].parentage=="biological" && !corrected.members[0].adopted);
    manual=corrected.members[0];
    manual.parentage="adopted";
    manual.adopted=true;
    assert(Put(corrected,manual).empty());
    assert(corrected.members[0].parentage=="adopted" && corrected.members[0].adopted);
    std::cout << "PASS adopted/biological corrections and manual authority survive provider refresh\n";

    State providerCorrection;
    auto stale=Child("Provider correction",300,"adopted",true,"Hearthfire","actor:300");
    Import(providerCorrection,stale);
    stale.parentage="biological";
    stale.adopted=false;
    Import(providerCorrection,stale);
    assert(providerCorrection.members[0].parentage=="biological" && providerCorrection.members[0].adopted);
    stale.parentage="adopted";
    stale.adopted=true;
    Import(providerCorrection,stale);
    assert(providerCorrection.members[0].parentage=="adopted" && providerCorrection.members[0].adopted);
    std::cout << "PASS same-provider corrections replace stale parentage and keep household adoption\n";

    State merging;
    auto first=Child("First record",400,"biological",false,"Provider A","provider:a");
    auto second=Child("Second record",0,"adopted",true,"Provider B","provider:b");
    assert(Put(merging,first).empty());
    assert(Put(merging,second).empty());
    second=merging.members[1];
    second.actor=400;
    const auto beforeMerge=Encode(merging);
    assert(!Merge(merging,second,merging.members[0].id).empty());
    assert(Encode(merging)==beforeMerge);
    second.edited=true;
    assert(Merge(merging,second,merging.members[0].id).empty());
    assert(merging.members[0].hidden && merging.members[1].parentage=="adopted" && merging.members[1].adopted);
    std::cout << "PASS conflicting merges refuse equally reliable conflicts and respect the player's correction\n";

    State hidden;
    auto visible=Child("Visible",500,"biological",false,"Verified provider","provider:visible");
    assert(Put(hidden,visible).empty());
    auto removed=Child("Removed duplicate",500,"adopted",true,"Hearthfire","actor:500");
    removed.hidden=true;
    assert(Put(hidden,removed).empty());
    assert(hidden.members.size()==2 && hidden.members[1].hidden);
    Import(hidden,visible);
    assert(hidden.members.size()==2 && hidden.members[1].hidden);
    std::cout << "PASS hidden duplicate history is retained without creating a visible duplicate\n";

    State repeated;
    auto registry=Child("Registry child",0,"unspecified",false,"Fertility Mode Reloaded","fmr-child:Registry child");
    Import(repeated,registry);
    const auto id=repeated.members[0].id;
    registry.stage="training"; Import(repeated,registry);
    registry.stage="adult"; Import(repeated,registry);
    registry.stage="child"; Import(repeated,registry);
    assert(repeated.members.size()==1 && repeated.members[0].id==id && repeated.members[0].stage=="child");
    std::cout << "PASS repeated provider imports are idempotent\n";

    Json legacy={
        {"nextId",4u},
        {"members",Json::array({
            Json{{"id",1u},{"actor",600u},{"otherParent",601u},{"name","Legacy FMR"},{"role","child"},
                 {"parentage","biological"},{"adopted",true},{"stage","child"},{"edited",false},
                 {"source","Fertility Mode Reloaded"},{"sourceKey","fmr-child:Legacy FMR"}},
            Json{{"id",2u},{"actor",602u},{"name","Manual correction"},{"role","child"},
                 {"parentage","biological"},{"adopted",true},{"stage","child"},{"edited",true},
                 {"source","Fertility Mode Reloaded"},{"sourceKey","fmr-child:Manual correction"}},
            Json{{"id",3u},{"actor",603u},{"name","Hidden history"},{"role","child"},
                 {"parentage","adopted"},{"adopted",true},{"stage","child"},{"hidden",true},
                 {"source","Hearthfire"},{"sourceKey","actor:603"}}
        })}
    };
    State migrated;
    assert(Decode(legacy.dump(),migrated));
    assert(migrated.members.size()==3);
    assert(migrated.members[0].parentage=="unspecified" && !migrated.members[0].adopted &&
           migrated.members[0].actor==600 && migrated.members[0].otherParent==601);
    assert(migrated.members[1].parentage=="biological" && migrated.members[1].adopted && migrated.members[1].edited);
    assert(migrated.members[2].hidden && migrated.members[2].parentage=="adopted");
    std::cout << "PASS legacy migration removes only unedited FMR relationship guesses\n";

    State roundTrip;
    assert(Decode(Encode(migrated),roundTrip));
    assert(Encode(migrated)==Encode(roundTrip));
    assert(!Decode("{broken",roundTrip));
    auto corrupt=Json::parse(Encode(migrated));
    corrupt["members"][1]["id"]=corrupt["members"][0]["id"];
    assert(!Decode(corrupt.dump(),roundTrip));
    corrupt=Json::parse(Encode(migrated));
    corrupt["members"][1]["actor"]=corrupt["members"][0]["actor"];
    assert(!Decode(corrupt.dump(),roundTrip));
    std::cout << "PASS save/load round trip and corrupt visible duplicate rejection\n";

    Member spouse;
    spouse.name="Spouse"; spouse.role="spouse"; spouse.parentage="adopted"; spouse.adopted=true;
    assert(Put(roundTrip,spouse).empty());
    assert(roundTrip.members.back().parentage=="unspecified" && !roundTrip.members.back().adopted);
    std::cout << "PASS spouse records cannot carry child-only relationship classifications\n";
}
