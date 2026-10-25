#include "LibraryBookReturn.h"
#include <cassert>
#include <iostream>
int main(){
    DovahHub::LibraryBookReturn state;
    assert(!state.OnMenu(true,10)&&!state.OnMenu(false,0)); // ordinary game book
    auto token=state.Begin(10);assert(state.Matches(token));
    assert(!state.OnMenu(false,0)); // no witnessed open, no false return
    assert(!state.OnMenu(true,10));assert(state.OnMenu(false,0));
    assert(!state.OnMenu(false,0)); // duplicate close consumed once
    state.Cancel();assert(!state.Matches(token));
    for(const auto book:{10u,20u,30u}){ // books, notes, journals use same menu
        token=state.Begin(book);assert(!state.OnMenu(true,book));assert(state.OnMenu(false,0));state.Cancel();
    }
    token=state.Begin(10);assert(!state.OnMenu(true,99));assert(!state.Matches(token));assert(!state.OnMenu(false,0));
    for(int reason=0;reason<3;++reason){ // load/revert, main menu, manual DovahHub open
        token=state.Begin(10);state.OnMenu(true,10);state.Cancel();
        assert(!state.Matches(token)&&!state.OnMenu(false,0));
    }
    const auto old=state.Begin(10),next=state.Begin(20);
    assert(!state.Matches(old)&&state.Matches(next));
    assert(!state.OnMenu(true,20)&&state.OnMenu(false,0));
    std::cout<<"PASS production Library handoff: own book only, witnessed open, once-only close, replacement, stale task cancellation, repeated books/notes/journals\n";
}
