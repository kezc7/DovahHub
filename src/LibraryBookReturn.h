#pragma once
#include <atomic>
#include <cstdint>

namespace DovahHub {
// One Library-owned book handoff, not a general menu history. Fields are
// game-thread-only; the epoch also lets the queued UI open detect cancellation.
struct LibraryBookReturn {
    std::atomic<std::uint64_t> epoch{0};
    std::uint32_t formId=0;
    bool seenOpen=false;
    std::uint64_t Begin(std::uint32_t book) {
        formId=book;seenOpen=false;return ++epoch;
    }
    void Cancel() {formId=0;seenOpen=false;++epoch;}
    bool Matches(std::uint64_t token) const {return epoch.load()==token;}
    bool OnMenu(bool opening,std::uint32_t target) {
        if(!formId)return false;
        if(opening){
            if(target==formId)seenOpen=true;else Cancel();
            return false;
        }
        if(!seenOpen)return false;
        formId=0;seenOpen=false;return true; // consumed once, before reopening
    }
};
}
