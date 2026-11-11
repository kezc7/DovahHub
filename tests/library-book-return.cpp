#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "LibraryBookReturn.h"
#include <iostream>
int main(){
    DovahHub::LibraryBookReturn state;
    CHECK(!state.OnMenu(true,10)&&!state.OnMenu(false,0)); // ordinary game book
    auto token=state.Begin(10);CHECK(state.Matches(token));
    CHECK(!state.OnMenu(false,0)); // no witnessed open, no false return
    CHECK(!state.OnMenu(true,10));CHECK(state.OnMenu(false,0));
    CHECK(!state.OnMenu(false,0)); // duplicate close consumed once
    state.Cancel();CHECK(!state.Matches(token));
    for(const auto book:{10u,20u,30u}){ // books, notes, journals use same menu
        token=state.Begin(book);CHECK(!state.OnMenu(true,book));CHECK(state.OnMenu(false,0));state.Cancel();
    }
    token=state.Begin(10);CHECK(!state.OnMenu(true,99));CHECK(!state.Matches(token));CHECK(!state.OnMenu(false,0));
    for(int reason=0;reason<3;++reason){ // load/revert, main menu, manual DovahHub open
        token=state.Begin(10);state.OnMenu(true,10);state.Cancel();
        CHECK(!state.Matches(token)&&!state.OnMenu(false,0));
    }
    const auto old=state.Begin(10),next=state.Begin(20);
    CHECK(!state.Matches(old)&&state.Matches(next));
    CHECK(!state.OnMenu(true,20)&&state.OnMenu(false,0));
    std::cout<<"PASS production Library handoff: own book only, witnessed open, once-only close, replacement, stale task cancellation, repeated books/notes/journals\n";
}
