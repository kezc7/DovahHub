#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include <cstdint>
#include <iostream>

// Same field types/layout as SKSE::MessagingInterface::Message, without the SDK.
struct Message
{
    const char* sender;
    std::uint32_t type;
    std::uint32_t dataLen;
    void* data;
};

#include "../build/post-load-game-production.inc"

int main()
{
    // SKSE 2.2.6 Hooks_SaveLoad.cpp sends (void*)result with dataLen 1.
    // Address 1 is intentionally not readable: the old expression would crash.
    Message message{ "SKSE", 3, 1, reinterpret_cast<void*>(std::uintptr_t{ 1 }) };
    static_assert(sizeof(bool) == 1);
    CHECK(PostLoadGameSucceeded(&message));
    message.data = nullptr;
    CHECK(!PostLoadGameSucceeded(&message));
    for (const auto length : { 0u, 2u, 8u, UINT32_MAX }) {
        message.dataLen = length;
        message.data = reinterpret_cast<void*>(std::uintptr_t{ 1 });
        CHECK(!PostLoadGameSucceeded(&message));
        message.data = nullptr;
        CHECK(!PostLoadGameSucceeded(&message));
    }
    // Repeated success/failure messages must not retain the previous result.
    message.dataLen = 1;
    for (const auto success : { true, false, true, false }) {
        message.data = reinterpret_cast<void*>(std::uintptr_t{ success });
        CHECK(PostLoadGameSucceeded(&message) == success);
    }
    std::cout << "PASS production SKSE post-load expression: success at address 1, null failure, invalid lengths and repeated loads without dereferencing data\n";
}
