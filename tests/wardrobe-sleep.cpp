#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include <array>
#include <iostream>
#include <map>
#include <string>
#include <vector>
#include "WardrobeRules.h"
namespace RE {
enum class SIT_SLEEP_STATE {kNormal=0,kWantToSit=1,kWaitingForSitAnim=2,kIsSitting=3,kWantToStand=4,kWantToSleep=5,kWaitingForSleepAnim=6,kIsSleeping=7,kWantToWake=8};
struct Keyword{int id;};
struct Location {std::vector<int> tags;Location* parentLoc=nullptr;bool HasKeyword(Keyword* k){for(int id:tags)if(id==k->id)return true;return false;}};
struct ActorState {SIT_SLEEP_STATE state=SIT_SLEEP_STATE::kNormal;SIT_SLEEP_STATE GetSitSleepState(){return state;}};
struct Cell {bool exterior=false;bool IsExteriorCell(){return exterior;}};
struct TESWeather {
    enum class WeatherDataFlag {kRainy=4,kSnow=8};
    struct Flags {int bits=0;bool any(WeatherDataFlag a,WeatherDataFlag b) const {return (bits&(static_cast<int>(a)|static_cast<int>(b)))!=0;}};
    struct Data {Flags flags;} data;
};
struct Sky {TESWeather* currentWeather=nullptr;static Sky* GetSingleton(){static Sky sky;return &sky;}};
struct Actor {ActorState state;Location* location=nullptr;Cell* cell=nullptr;ActorState* AsActorState(){return &state;}Location* GetCurrentLocation(){return location;}Cell* GetParentCell(){return cell;}};
}
enum {kWardrobeAdventuring,kWardrobeTown,kWardrobeHome,kWardrobeSleep,kWardrobeCastle,kWardrobeCold};
RE::Keyword house{1},town{2},inn{3},castle{4};
RE::Keyword* g_kwPlayerHouse=&house;
RE::Keyword* g_kwCastle=&castle;
std::vector<RE::Keyword*> g_kwTownish{&town,&inn};
bool snowy=false;
bool WardrobeSnowyRegion(RE::Cell*){return snowy;}
#include "../build/wardrobe-sleep-production.inc"
int main(){
    RE::Location home{{1}},city{{2}},tavern{{3}},wilds{{}};
    RE::Actor actor;actor.location=&home;
    for(int state=0;state<=8;++state){actor.state.state=static_cast<RE::SIT_SLEEP_STATE>(state);
        CHECK(WardrobeSituationOf(&actor)==(state==7?kWardrobeSleep:kWardrobeHome));}
    for(auto state:{RE::SIT_SLEEP_STATE::kNormal,RE::SIT_SLEEP_STATE::kWantToSleep,RE::SIT_SLEEP_STATE::kWaitingForSleepAnim,RE::SIT_SLEEP_STATE::kNormal}){
        actor.state.state=state;CHECK(WardrobeSituationOf(&actor)==kWardrobeHome);}
    // Zora and Lydia's slots, defaults and fallbacks, through the same rules production resolves with.
    using namespace DovahHub::WardrobeRules;
    const auto exists=[](int id){return id>=1&&id<=6;};
    int noRoll=0;const auto none=[&noRoll](int){return noRoll;};
    Plan zora;zora.usual=1;zora.slots={0,0,2,-1,0,0};
    Plan lydia;lydia.usual=6;lydia.slots={0,0,3,4,0,0};
    actor.state.state=RE::SIT_SLEEP_STATE::kNormal;
    CHECK(Resolve(zora,WardrobeSituationOf(&actor),false,exists,none)==2);
    CHECK(Resolve(lydia,WardrobeSituationOf(&actor),false,exists,none)==3);
    actor.state.state=RE::SIT_SLEEP_STATE::kIsSleeping;
    CHECK(Resolve(zora,WardrobeSituationOf(&actor),false,exists,none)==0); // intentional own-outfit Bed choice
    CHECK(Resolve(lydia,WardrobeSituationOf(&actor),false,exists,none)==4);
    actor.state.state=RE::SIT_SLEEP_STATE::kWantToWake;
    CHECK(Resolve(zora,WardrobeSituationOf(&actor),false,exists,none)==2);
    actor.location=&city;CHECK(WardrobeSituationOf(&actor)==kWardrobeTown);
    actor.location=&tavern;CHECK(WardrobeSituationOf(&actor)==kWardrobeTown);
    actor.location=&wilds;CHECK(WardrobeSituationOf(&actor)==kWardrobeAdventuring);
    actor.location=nullptr;CHECK(WardrobeSituationOf(&actor)==kWardrobeAdventuring);
    RE::Location bedroom{{3},&home},district{{},&city},cycle{{}};
    actor.location=&bedroom;CHECK(WardrobeSituationOf(&actor)==kWardrobeHome);
    actor.location=&district;CHECK(WardrobeSituationOf(&actor)==kWardrobeTown);
    cycle.parentLoc=&cycle;actor.location=&cycle;CHECK(WardrobeSituationOf(&actor)==kWardrobeAdventuring);
    actor.state.state=RE::SIT_SLEEP_STATE::kIsSleeping;CHECK(WardrobeSituationOf(&actor)==kWardrobeSleep);
    lydia.slots[kSleep]=0;CHECK(Resolve(lydia,kWardrobeSleep,false,exists,none)==6);
    lydia.slots[kSleep]=99;CHECK(Resolve(lydia,kWardrobeSleep,false,exists,none)==6);
    CHECK(Resolve(Plan{},kWardrobeHome,false,exists,none)==0);
    // DHUB-116: a palace in a city is a castle; outdoors in rain or snow, or in a snowy region, is cold; indoors never.
    actor.state.state=RE::SIT_SLEEP_STATE::kNormal;
    RE::Location palace{{4},&city};
    actor.location=&palace;CHECK(WardrobeSituationOf(&actor)==kWardrobeCastle);
    RE::Cell outside{true},inside{false};
    RE::TESWeather rain,snow,clear;rain.data.flags.bits=4;snow.data.flags.bits=8;
    actor.location=&wilds;actor.cell=&outside;
    RE::Sky::GetSingleton()->currentWeather=&clear;CHECK(WardrobeSituationOf(&actor)==kWardrobeAdventuring);
    RE::Sky::GetSingleton()->currentWeather=&rain;CHECK(WardrobeSituationOf(&actor)==kWardrobeCold);
    RE::Sky::GetSingleton()->currentWeather=&snow;CHECK(WardrobeSituationOf(&actor)==kWardrobeCold);
    RE::Sky::GetSingleton()->currentWeather=nullptr;CHECK(WardrobeSituationOf(&actor)==kWardrobeAdventuring);
    snowy=true;CHECK(WardrobeSituationOf(&actor)==kWardrobeCold);
    actor.cell=&inside;CHECK(WardrobeSituationOf(&actor)==kWardrobeAdventuring); // the snowy region's inns and caves aren't cold
    actor.cell=nullptr;CHECK(WardrobeSituationOf(&actor)==kWardrobeAdventuring);
    actor.cell=&outside;actor.location=&city;CHECK(WardrobeSituationOf(&actor)==kWardrobeTown); // snow in town is town
    std::cout<<"PASS production wardrobe classifier: only actual sleep uses Bed; pending/walk/sit/wake use location; Castle, Cold outdoors only; Zora/Lydia slots, defaults and fallbacks unchanged\n";
}
