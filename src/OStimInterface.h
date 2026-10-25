#pragma once

#include <cstdint>

// The few OStim Standalone plugin-interface functions we call, declared here (OStim is GPL-3.0,
// so its headers aren't vendored). These are C++ interfaces shared across DLLs, so the virtual
// function order must match OStim's exactly. Only the leading functions up to the last one
// used are declared; the vtable layout is unaffected.
namespace OStim
{
    class PluginInterface
    {
    public:
        virtual ~PluginInterface() = default;  // OStim's first vtable slot
        virtual std::uint32_t getVersion() = 0;
    };

    class InterfaceMap
    {
    public:
        virtual PluginInterface* queryInterface(const char* name) = 0;
    };

    // Sent to "OStim" through SKSE messaging; OStim fills in interfaceMap
    // during the (synchronous) dispatch.
    struct InterfaceExchangeMessage
    {
        enum : std::uint32_t
        {
            MESSAGE_TYPE = 'OST'
        };

        InterfaceMap* interfaceMap = nullptr;
    };

    class ThreadActor
    {
    public:
        virtual void* getGameActor() = 0;  // an RE::Actor*
    };

    class Thread
    {
    public:
        virtual std::int32_t getThreadID() = 0;
        virtual bool isPlayerThread() = 0;
        virtual std::uint32_t getActorCount() = 0;
        virtual ThreadActor* getActor(std::uint32_t position) = 0;
    };

    // No virtual destructor: OStim's has none, and one would shift listen().
    class ThreadEventListener
    {
    public:
        virtual void listen(Thread* thread) = 0;
    };

    class ThreadInterface : public PluginInterface
    {
    public:
        inline static const char* NAME = "Threads";

        virtual Thread* getThread(std::int32_t threadID) = 0;
        virtual void registerThreadStartListener(ThreadEventListener* listener) = 0;
    };
}
