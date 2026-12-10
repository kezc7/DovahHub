// DovahMenu_API.h stays binary-compatible: the descriptor and the function table keep the layout every
// suite mod was built against (0.2.3's, with FindKeyOwner and GetHotkey appended). Checked at compile time
// on x64; a moved or resized member fails the build of the tests.
#define DOVAHMENU_API_NO_LOADER
#include "api/DovahMenu_API.h"
#define DOVAHHUB_API_NO_LOADER
#include "api/DovahHub_API.h"

#include <cstddef>

namespace
{
    namespace API = DOVAHMENU_API;
    static_assert(API::kApiVersion1 == 1);
    static_assert(sizeof(API::EntryId) == 4 && sizeof(API::Result) == 4 && sizeof(API::Framework) == 1);
    static_assert(static_cast<int>(API::Result::Ok) == 0 && static_cast<int>(API::Result::NotReady) == 5 && static_cast<int>(API::Result::Busy) == 6);

    static_assert(offsetof(API::EntryDesc, size) == 0);
    static_assert(offsetof(API::EntryDesc, id) == 8);
    static_assert(offsetof(API::EntryDesc, name) == 16);
    static_assert(offsetof(API::EntryDesc, description) == 24);
    static_assert(offsetof(API::EntryDesc, version) == 32);
    static_assert(offsetof(API::EntryDesc, hotkey) == 40);
    static_assert(offsetof(API::EntryDesc, framework) == 48);
    static_assert(offsetof(API::EntryDesc, onOpen) == 56);
    static_assert(offsetof(API::EntryDesc, user) == 64);
    static_assert(sizeof(API::EntryDesc) == 72);

    static_assert(offsetof(API::DovahMenuApi1, apiVersion) == 0);
    static_assert(offsetof(API::DovahMenuApi1, hostVersion) == 8);
    static_assert(offsetof(API::DovahMenuApi1, hostVersionNumber) == 16);
    static_assert(offsetof(API::DovahMenuApi1, Register) == 24);
    static_assert(offsetof(API::DovahMenuApi1, Unregister) == 32);
    static_assert(offsetof(API::DovahMenuApi1, SetEnabled) == 40);
    static_assert(offsetof(API::DovahMenuApi1, SetHotkey) == 48);
    static_assert(offsetof(API::DovahMenuApi1, SetText) == 56);
    static_assert(offsetof(API::DovahMenuApi1, IsOpen) == 64);
    static_assert(offsetof(API::DovahMenuApi1, Open) == 72);
    static_assert(offsetof(API::DovahMenuApi1, Close) == 80);
    static_assert(offsetof(API::DovahMenuApi1, FindKeyOwner) == 88);
    static_assert(offsetof(API::DovahMenuApi1, GetHotkey) == 96);
    static_assert(sizeof(API::DovahMenuApi1) == 104);

    // The function types, so a changed parameter list fails too.
    static_assert(std::is_same_v<decltype(API::DovahMenuApi1::Register), API::Result (*)(const API::EntryDesc*, API::EntryId*)>);
    static_assert(std::is_same_v<decltype(API::DovahMenuApi1::SetEnabled), API::Result (*)(API::EntryId, bool)>);
    static_assert(std::is_same_v<decltype(API::DovahMenuApi1::SetText), API::Result (*)(API::EntryId, const char*, const char*, const char*)>);
    static_assert(std::is_same_v<decltype(API::DovahMenuApi1::FindKeyOwner), const char* (*)(const char*)>);

    // DHUB-74: DovahMenu's self-test registers through DovahHub 0.98.0's calls, appended straight after
    // 0.97.7's ReleasePreview (src/api/DovahHub_API.h).
    namespace DH = DOVAHHUB_API;
    static_assert(offsetof(DH::DovahHubApi1, RegisterSelfTest) == offsetof(DH::DovahHubApi1, ReleasePreview) + sizeof(void*));
    static_assert(offsetof(DH::DovahHubApi1, ReportSelfTestStep) == offsetof(DH::DovahHubApi1, RegisterSelfTest) + sizeof(void*));
    static_assert(offsetof(DH::DovahHubApi1, FinishSelfTest) == offsetof(DH::DovahHubApi1, ReportSelfTestStep) + sizeof(void*));
    // DHUB-214: built into DovahHub, the list uses DovahHub's own header, whose table has grown at its end since.
    static_assert(sizeof(DH::DovahHubApi1) >= offsetof(DH::DovahHubApi1, FinishSelfTest) + sizeof(void*));
    static_assert(std::is_same_v<DH::SelfTestStartFn, void (*)(const char*, void*)>);
    static_assert(std::is_same_v<decltype(DH::DovahHubApi1::RegisterSelfTest), DH::Result (*)(DH::ModuleId, DH::SelfTestStartFn, void*)>);
    static_assert(std::is_same_v<decltype(DH::DovahHubApi1::ReportSelfTestStep), DH::Result (*)(DH::ModuleId, const char*)>);
    static_assert(std::is_same_v<decltype(DH::DovahHubApi1::FinishSelfTest), DH::Result (*)(DH::ModuleId)>);
    static_assert(DH::kHostWithSelfTest == 9800 && DH::kSelfTestTimeoutSeconds == 180);
}
