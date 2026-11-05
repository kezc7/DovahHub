#undef NDEBUG
#include <array>
#include <cassert>
#include <iostream>
#include <map>
#include <string>
#include <vector>
namespace RE {
enum class SIT_SLEEP_STATE {kNormal=0,kWantToSit=1,kWaitingForSitAnim=2,kIsSitting=3,kWantToStand=4,kWantToSleep=5,kWaitingForSleepAnim=6,kIsSleeping=7,kWantToWake=8};
struct Keyword{int id;};
struct Location {std::vector<int> tags;Location* parentLoc=nullptr;bool HasKeyword(Keyword* k){for(int id:tags)if(id==k->id)return true;return false;}};
struct ActorState {SIT_SLEEP_STATE state=SIT_SLEEP_STATE::kNormal;SIT_SLEEP_STATE GetSitSleepState(){return state;}};
struct Actor {ActorState state;Location* location=nullptr;ActorState* AsActorState(){return &state;}Location* GetCurrentLocation(){return location;}};
}
enum {kWardrobeAdventuring,kWardrobeTown,kWardrobeHome,kWardrobeSleep};
RE::Keyword house{1},town{2},inn{3};
RE::Keyword* g_kwPlayerHouse=&house;
std::vector<RE::Keyword*> g_kwTownish{&town,&inn};
struct {std::map<std::string,std::array<int,4>> situations;std::map<std::string,int> assignments;} g_wardrobe;
const int* WardrobeOutfitById(int id){static const int present=1;return id>=1&&id<=6?&present:nullptr;}
#include "../build/wardrobe-sleep-production.inc"
int main(){
    RE::Location home{{1}},city{{2}},tavern{{3}},wilds{{}};
    RE::Actor actor;actor.location=&home;
    for(int state=0;state<=8;++state){actor.state.state=static_cast<RE::SIT_SLEEP_STATE>(state);
        assert(WardrobeSituationOf(&actor)==(state==7?kWardrobeSleep:kWardrobeHome));}
    for(auto state:{RE::SIT_SLEEP_STATE::kNormal,RE::SIT_SLEEP_STATE::kWantToSleep,RE::SIT_SLEEP_STATE::kWaitingForSleepAnim,RE::SIT_SLEEP_STATE::kNormal}){
        actor.state.state=state;assert(WardrobeSituationOf(&actor)==kWardrobeHome);}
    g_wardrobe.assignments={{"Zora",1},{"Lydia",6}};
    g_wardrobe.situations={{"Zora",{0,0,2,-1}},{"Lydia",{0,0,3,4}}};
    actor.state.state=RE::SIT_SLEEP_STATE::kNormal;
    assert(WardrobeResolve("Zora",WardrobeSituationOf(&actor))==2);
    assert(WardrobeResolve("Lydia",WardrobeSituationOf(&actor))==3);
    actor.state.state=RE::SIT_SLEEP_STATE::kIsSleeping;
    assert(WardrobeResolve("Zora",WardrobeSituationOf(&actor))==0); // intentional own-outfit Bed choice
    assert(WardrobeResolve("Lydia",WardrobeSituationOf(&actor))==4);
    actor.state.state=RE::SIT_SLEEP_STATE::kWantToWake;
    assert(WardrobeResolve("Zora",WardrobeSituationOf(&actor))==2);
    actor.location=&city;assert(WardrobeSituationOf(&actor)==kWardrobeTown);
    actor.location=&tavern;assert(WardrobeSituationOf(&actor)==kWardrobeTown);
    actor.location=&wilds;assert(WardrobeSituationOf(&actor)==kWardrobeAdventuring);
    actor.location=nullptr;assert(WardrobeSituationOf(&actor)==kWardrobeAdventuring);
    RE::Location bedroom{{3},&home},district{{},&city},cycle{{}};
    actor.location=&bedroom;assert(WardrobeSituationOf(&actor)==kWardrobeHome);
    actor.location=&district;assert(WardrobeSituationOf(&actor)==kWardrobeTown);
    cycle.parentLoc=&cycle;actor.location=&cycle;assert(WardrobeSituationOf(&actor)==kWardrobeAdventuring);
    actor.state.state=RE::SIT_SLEEP_STATE::kIsSleeping;assert(WardrobeSituationOf(&actor)==kWardrobeSleep);
    g_wardrobe.situations["Lydia"][3]=0;assert(WardrobeResolve("Lydia",kWardrobeSleep)==6);
    g_wardrobe.situations["Lydia"][3]=99;assert(WardrobeResolve("Lydia",kWardrobeSleep)==6);
    assert(WardrobeResolve("unassigned",kWardrobeHome)==0);
    std::cout<<"PASS production wardrobe classifier/resolver: only actual sleep uses Bed; pending/walk/sit/wake use location; Zora/Lydia slots, defaults and fallbacks unchanged\n";
}
