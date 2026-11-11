#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "FamilyState.h"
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
    CHECK(ReadReloadedStage(0,status) && status.stage=="child" && status.parentage=="unspecified" && !status.adopted);
    CHECK(ReadReloadedStage(1,status) && status.stage=="training" && status.parentage=="unspecified" && !status.adopted);
    CHECK(ReadReloadedStage(2,status) && status.stage=="adult" && status.parentage=="unspecified" && !status.adopted);
    CHECK(ReadReloadedStage(3,status) && status.stage=="child" && status.parentage=="unspecified" && !status.adopted);
    status.parentage="biological"; status.adopted=true;
    CHECK(ReadReloadedStage(1,status) && status.parentage=="biological" && status.adopted);
    CHECK(!ReadReloadedStage(4,status) && !ReadReloadedStage(-1,status));
    std::cout << "PASS lifecycle status does not invent or erase relationship data\n";

    State imported;
    auto biological=Child("Biological child",100,"biological",false,"Verified provider","provider:bio");
    Import(imported,biological);
    CHECK(imported.members.size()==1 && imported.members[0].parentage=="biological" && !imported.members[0].adopted);
    auto adopted=Child("Adopted child",101,"adopted",false,"Hearthfire","actor:101");
    Import(imported,adopted);
    CHECK(imported.members.size()==2 && imported.members[1].parentage=="adopted" && imported.members[1].adopted);
    auto unknown=Child("Unknown child",0,"unspecified",false,"Fertility Mode Reloaded","fmr-child:Unknown child");
    Import(imported,unknown);
    CHECK(imported.members.size()==3 && imported.members[2].parentage=="unspecified" && !imported.members[2].adopted && imported.members[2].actor==0);
    unknown.parentage="adopted";
    unknown.adopted=true;
    Import(imported,unknown);
    CHECK(imported.members.size()==3 && imported.members[2].parentage=="unspecified" && !imported.members[2].adopted);
    std::cout << "PASS biological, adoptive and unknown parentage remain distinct\n";

    State corrected;
    auto household=Child("Correction",200,"adopted",true,"Hearthfire","actor:200");
    Import(corrected,household);
    auto manual=corrected.members[0];
    manual.parentage="biological";
    manual.adopted=false;
    manual.edited=true;
    CHECK(Put(corrected,manual).empty());
    CHECK(corrected.members[0].parentage=="biological" && !corrected.members[0].adopted);
    auto providerRefresh=household;
    providerRefresh.parentage="adopted";
    providerRefresh.adopted=true;
    Import(corrected,providerRefresh);
    CHECK(corrected.members[0].parentage=="biological" && !corrected.members[0].adopted);
    manual=corrected.members[0];
    manual.parentage="adopted";
    manual.adopted=true;
    CHECK(Put(corrected,manual).empty());
    CHECK(corrected.members[0].parentage=="adopted" && corrected.members[0].adopted);
    std::cout << "PASS adopted/biological corrections and manual authority survive provider refresh\n";

    State providerCorrection;
    auto stale=Child("Provider correction",300,"adopted",true,"Hearthfire","actor:300");
    Import(providerCorrection,stale);
    stale.parentage="biological";
    stale.adopted=false;
    Import(providerCorrection,stale);
    CHECK(providerCorrection.members[0].parentage=="biological" && providerCorrection.members[0].adopted);
    stale.parentage="adopted";
    stale.adopted=true;
    Import(providerCorrection,stale);
    CHECK(providerCorrection.members[0].parentage=="adopted" && providerCorrection.members[0].adopted);
    std::cout << "PASS same-provider corrections replace stale parentage and keep household adoption\n";

    State merging;
    auto first=Child("First record",400,"biological",false,"Provider A","provider:a");
    auto second=Child("Second record",0,"adopted",true,"Provider B","provider:b");
    CHECK(Put(merging,first).empty());
    CHECK(Put(merging,second).empty());
    second=merging.members[1];
    second.actor=400;
    const auto beforeMerge=Encode(merging);
    CHECK(!Merge(merging,second,merging.members[0].id).empty());
    CHECK(Encode(merging)==beforeMerge);
    second.edited=true;
    CHECK(Merge(merging,second,merging.members[0].id).empty());
    CHECK(merging.members[0].hidden && merging.members[1].parentage=="adopted" && merging.members[1].adopted);
    std::cout << "PASS conflicting merges refuse equally reliable conflicts and respect the player's correction\n";

    State hidden;
    auto visible=Child("Visible",500,"biological",false,"Verified provider","provider:visible");
    CHECK(Put(hidden,visible).empty());
    auto removed=Child("Removed duplicate",500,"adopted",true,"Hearthfire","actor:500");
    removed.hidden=true;
    CHECK(Put(hidden,removed).empty());
    CHECK(hidden.members.size()==2 && hidden.members[1].hidden);
    Import(hidden,visible);
    CHECK(hidden.members.size()==2 && hidden.members[1].hidden);
    std::cout << "PASS hidden duplicate history is retained without creating a visible duplicate\n";

    State repeated;
    auto registry=Child("Registry child",0,"unspecified",false,"Fertility Mode Reloaded","fmr-child:Registry child");
    Import(repeated,registry);
    const auto id=repeated.members[0].id;
    registry.stage="training"; Import(repeated,registry);
    registry.stage="adult"; Import(repeated,registry);
    registry.stage="child"; Import(repeated,registry);
    CHECK(repeated.members.size()==1 && repeated.members[0].id==id && repeated.members[0].stage=="child");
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
    CHECK(Decode(legacy.dump(),migrated));
    CHECK(migrated.members.size()==3);
    CHECK(migrated.members[0].parentage=="unspecified" && !migrated.members[0].adopted &&
           migrated.members[0].actor==600 && migrated.members[0].otherParent==601);
    CHECK(migrated.members[1].parentage=="biological" && migrated.members[1].adopted && migrated.members[1].edited);
    CHECK(migrated.members[2].hidden && migrated.members[2].parentage=="adopted");
    std::cout << "PASS legacy migration removes only unedited FMR relationship guesses\n";

    State roundTrip;
    CHECK(Decode(Encode(migrated),roundTrip));
    CHECK(Encode(migrated)==Encode(roundTrip));
    CHECK(!Decode("{broken",roundTrip));
    auto corrupt=Json::parse(Encode(migrated));
    corrupt["members"][1]["id"]=corrupt["members"][0]["id"];
    CHECK(!Decode(corrupt.dump(),roundTrip));
    corrupt=Json::parse(Encode(migrated));
    corrupt["members"][1]["actor"]=corrupt["members"][0]["actor"];
    CHECK(!Decode(corrupt.dump(),roundTrip));
    std::cout << "PASS save/load round trip and corrupt visible duplicate rejection\n";

    Member spouse;
    spouse.name="Spouse"; spouse.role="spouse"; spouse.parentage="adopted"; spouse.adopted=true;
    CHECK(Put(roundTrip,spouse).empty());
    CHECK(roundTrip.members.back().parentage=="unspecified" && !roundTrip.members.back().adopted);
    std::cout << "PASS spouse records cannot carry child-only relationship classifications\n";

    // DHUB-79: GetFamilyJson. Keys from the game, removed members left out, registry children first in birth order.
    {
        State family;
        Member wife; wife.name="Lydia"; wife.role="spouse"; wife.actor=0x13BAB; wife.source="Marriage quest"; wife.sourceKey="actor:1";
        CHECK(Put(family,wife).empty());
        CHECK(Put(family,Child("Lucia",0x1A2B3,"adopted",true,"Hearthfire","actor:2")).empty());
        family.members.back().otherParent=0x13BAB;
        Member eldest=Child("Aela the Younger",0,"unspecified",false,"Fertility Mode Reloaded","fmr-child:Aela the Younger"); eldest.stage="baby";
        Member younger=Child("Bran",0x2222,"unspecified",false,"Fertility Mode Reloaded","fmr-child:Bran"); younger.stage="training";
        Import(family,eldest); Import(family,younger);
        Member gone=Child("Gone",0x3333,"biological",false,"Manual",""); CHECK(Put(family,gone).empty());
        family.members.back().hidden=true;
        const auto actor=[](std::uint32_t id) {
            DovahHub::Family::ApiActor out;
            if (id==0x13BAB) out.key="Skyrim.esm|0x13BAB";
            else if (id==0x1A2B3) out.key="Skyrim.esm|0x1A2B3";
            else if (id==0x2222) { out.key="Fertility Mode.esm|0x2222"; out.dead=true; }
            return out;
        };
        const auto api=DovahHub::Family::ApiJson(family,actor);
        CHECK(api["spouses"].size()==1 && api["spouses"][0]["key"]=="Skyrim.esm|0x13BAB" && api["spouses"][0]["name"]=="Lydia" &&
              api["spouses"][0]["source"]=="Marriage quest" && api["spouses"][0]["dead"]==false && !api["spouses"][0].contains("stage"));
        const auto& kids=api["children"];
        CHECK(kids.size()==3);  // the removed one is left out
        CHECK(kids[0]["name"]=="Aela the Younger" && kids[0]["birthOrder"]==1 && kids[0]["key"]=="" && kids[0]["stage"]=="baby");
        CHECK(kids[1]["name"]=="Bran" && kids[1]["birthOrder"]==2 && kids[1]["dead"]==true && kids[1]["key"]=="Fertility Mode.esm|0x2222");
        CHECK(kids[2]["name"]=="Lucia" && kids[2]["birthOrder"].is_null() && kids[2]["otherParent"]=="Skyrim.esm|0x13BAB" &&
              kids[2]["parentage"]=="adopted" && kids[2]["adopted"]==true && kids[2]["source"]=="Hearthfire");
        CHECK(DovahHub::Family::ApiJson(State{},actor)==Json({{"spouses",Json::array()},{"children",Json::array()}}));

        // kMsgFamilyChanged fires on what a module sees change, not on a re-read that finds the same family.
        const auto before=DovahHub::Family::ApiSignature(family);
        Import(family,eldest);
        CHECK(DovahHub::Family::ApiSignature(family)==before);
        family.members[1].stage="adult";
        CHECK(DovahHub::Family::ApiSignature(family)!=before);
        const auto grown=DovahHub::Family::ApiSignature(family);
        family.members[0].hidden=true;
        CHECK(DovahHub::Family::ApiSignature(family)!=grown);
        CHECK(DovahHub::Family::ApiSignature(State{}).empty());
    }
    std::cout << "PASS GetFamilyJson: spouses and children with keys, removed members left out, registry children eldest first; changes seen\n";
}
