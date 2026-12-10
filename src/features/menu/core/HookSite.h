#pragma once
// Checks a 5-byte relative call (E8 rel32) before it is rewritten, without the game, so it can be
// tested. Several plugins hook the same input dispatch call (DovahWheel, Wheeler and others), so the
// call may already point at another plugin's detour; that is fine to chain after. What must not be
// rewritten is a call that is not one, or one into the game that is not the function expected.

#include <cstdint>
#include <cstring>

namespace DovahMenu::Core::Hook
{
    enum class Site
    {
        NotACall,    // the byte at the site is not E8: wrong offset or a patched game; do not hook
        Expected,    // the call goes to the expected game function
        Chained,     // the call goes outside the game image: another plugin's detour, chained after
        Unverified,  // the call goes into the game, but no expected target is known for this runtime
        Unexpected,  // the call goes into the game, somewhere else than expected; do not hook
    };

    // The absolute target of the E8 rel32 call starting at a_site (whose bytes are a_bytes).
    inline std::uintptr_t CallTarget(std::uintptr_t a_site, const std::uint8_t* a_bytes)
    {
        std::int32_t displacement = 0;
        std::memcpy(&displacement, a_bytes + 1, sizeof(displacement));
        return a_site + 5 + static_cast<std::intptr_t>(displacement);
    }

    // a_imageBegin/a_imageEnd: the game executable's mapped image. a_expected: the expected target, or 0
    // when it is not known for the running game version.
    inline Site Classify(std::uintptr_t a_site, const std::uint8_t* a_bytes, std::uintptr_t a_imageBegin,
                         std::uintptr_t a_imageEnd, std::uintptr_t a_expected)
    {
        if (a_bytes[0] != 0xE8) {
            return Site::NotACall;
        }
        const auto target = CallTarget(a_site, a_bytes);
        if (a_expected != 0 && target == a_expected) {
            return Site::Expected;
        }
        if (target < a_imageBegin || target >= a_imageEnd) {
            return Site::Chained;
        }
        return a_expected == 0 ? Site::Unverified : Site::Unexpected;
    }

    // Where a detour's code really starts: SKSE trampolines and most hook libraries put a jump in front
    // (E9 rel32, FF 25 [rip+disp32] with the address beside it, or 48 B8 imm64 FF E0). Follows up to
    // a_hops of them. a_read(address, count) returns a pointer to that many readable bytes, or nullptr.
    template <class Read>
    std::uintptr_t FollowJumps(std::uintptr_t a_at, Read a_read, int a_hops = 4)
    {
        for (int hop = 0; hop < a_hops; ++hop) {
            const std::uint8_t* code = a_read(a_at, 12);
            if (!code) {
                break;
            }
            if (code[0] == 0xE9) {
                std::int32_t displacement = 0;
                std::memcpy(&displacement, code + 1, sizeof(displacement));
                a_at = a_at + 5 + static_cast<std::intptr_t>(displacement);
            } else if (code[0] == 0xFF && code[1] == 0x25) {
                std::int32_t displacement = 0;
                std::memcpy(&displacement, code + 2, sizeof(displacement));
                const std::uint8_t* slot = a_read(a_at + 6 + static_cast<std::intptr_t>(displacement), 8);
                if (!slot) {
                    break;
                }
                std::uint64_t next = 0;
                std::memcpy(&next, slot, sizeof(next));
                a_at = static_cast<std::uintptr_t>(next);
            } else if (code[0] == 0x48 && code[1] == 0xB8 && code[10] == 0xFF && code[11] == 0xE0) {
                std::uint64_t next = 0;
                std::memcpy(&next, code + 2, sizeof(next));
                a_at = static_cast<std::uintptr_t>(next);
            } else {
                break;
            }
        }
        return a_at;
    }

    inline bool Installable(Site a_site)
    {
        return a_site == Site::Expected || a_site == Site::Chained || a_site == Site::Unverified;
    }

    inline const char* Name(Site a_site)
    {
        switch (a_site) {
        case Site::NotACall: return "not a call";
        case Site::Expected: return "calls the expected input dispatch";
        case Site::Chained: return "already hooked by another plugin; chaining after it";
        case Site::Unverified: return "calls into the game; target not checked on this runtime";
        case Site::Unexpected: return "calls an unexpected game function";
        default: return "?";
        }
    }
}
