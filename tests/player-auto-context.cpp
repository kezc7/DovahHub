#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include <atomic>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace RE {
enum class SIT_SLEEP_STATE { kNormal=0, kWantToSleep=5, kWaitingForSleepAnim=6, kIsSleeping=7, kWantToWake=8 };
struct SleepWaitMenu { static constexpr std::string_view MENU_NAME="Sleep/Wait Menu"; };
struct ActorState { SIT_SLEEP_STATE state=SIT_SLEEP_STATE::kNormal; auto GetSitSleepState(){return state;} };
struct PlayerCharacter {
    inline static PlayerCharacter* instance=nullptr;
    ActorState state; bool loaded=true; int situation=2;
    static auto GetSingleton(){return instance;}
    bool Is3DLoaded(){return loaded;}
    ActorState* AsActorState(){return &state;}
};
struct UI {
    inline static UI* instance=nullptr;
    bool paused=false, sleep=false;
    static auto GetSingleton(){return instance;}
    bool GameIsPaused(){return paused;}
    bool IsMenuOpen(std::string_view name){return sleep && name==SleepWaitMenu::MENU_NAME;}
};
}
std::atomic_bool g_saveReady{true};
bool g_isOpen=false, g_closePending=false, inventoryBusy=false;
constexpr int kWardrobeSleep=3;
bool PlayerOutfitInventoryBusy(){return inventoryBusy;}
void PlayerAutoOutfitAnnounce(bool,const std::string&){}
// DHUB-116: the player's outfits know four situations; PlayerSituationOf maps Castle and Cold onto them.
int PlayerSituationOf(RE::PlayerCharacter* player){return player->situation;}
std::vector<int> requests;
int applied=0;
namespace DovahHub::PlayerOutfits {
void Tick(int situation,bool(*busy)(),void(*)(bool,const std::string&)) {
    requests.push_back(situation);
    if(!busy()) ++applied;
}
}
#include "../build/player-auto-context-production.inc"
int main()
{
    RE::UI ui; RE::UI::instance=&ui;
    RE::PlayerCharacter player; RE::PlayerCharacter::instance=&player;
    PlayerAutoOutfitTick(false); CHECK(requests.back()==2);
    ui.paused=true; PlayerAutoOutfitTick(false); CHECK(requests.size()==1);
    ui.sleep=true; PlayerAutoOutfitTick(false); CHECK(requests.size()==1); // T is waiting, not bed
    for(auto state:{RE::SIT_SLEEP_STATE::kWantToSleep,RE::SIT_SLEEP_STATE::kWaitingForSleepAnim,RE::SIT_SLEEP_STATE::kIsSleeping}) {
        player.state.state=state; PlayerAutoOutfitTick(false); CHECK(requests.back()==3);
    }
    inventoryBusy=true; const int before=applied;
    PlayerAutoOutfitTick(false); CHECK(applied==before);
    inventoryBusy=false; PlayerAutoOutfitTick(false); CHECK(applied==before+1 && requests.back()==3);
    std::cout<<"PASS paused bed-menu retries recover from a busy inventory\n";
    ui.sleep=false; const auto calls=requests.size();
    PlayerAutoOutfitTick(false); CHECK(requests.size()==calls); // another paused menu
    player.state.state=RE::SIT_SLEEP_STATE::kWantToSleep;
    PlayerAutoOutfitTick(true); CHECK(requests.size()==calls+1 && requests.back()==3);
    player.state.state=RE::SIT_SLEEP_STATE::kNormal;
    PlayerAutoOutfitTick(true); CHECK(requests.size()==calls+1); // stale event cannot dress a waiting player
    ui.paused=false; player.state.state=RE::SIT_SLEEP_STATE::kWantToWake;
    PlayerAutoOutfitTick(false); CHECK(requests.back()==2);
    const auto safe=requests.size();
    g_isOpen=true; PlayerAutoOutfitTick(false); g_isOpen=false;
    g_closePending=true; PlayerAutoOutfitTick(false); g_closePending=false;
    g_saveReady=false; PlayerAutoOutfitTick(false); g_saveReady=true;
    player.loaded=false; PlayerAutoOutfitTick(false); player.loaded=true;
    RE::PlayerCharacter::instance=nullptr; PlayerAutoOutfitTick(false);
    CHECK(requests.size()==safe);
    std::cout<<"PASS waiting/other paused menus are excluded; waking restores location; hub/load guards retained\n";
}
