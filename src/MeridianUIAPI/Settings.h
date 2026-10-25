// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace Meridian::UI
{
    enum class RendererType : char
    {
        DeferredContext = 0,
        SyncCopy = 1,
        RingBuffer = 2,
    };

    struct Settings
    {
        std::uint32_t structSize = sizeof(Settings);
        int remoteDebuggingPort = 0;
        bool nativeMenuLangSwitching = true;
        RendererType rendererType = RendererType::RingBuffer;
        char pad1[2] = {};
    };
    static_assert(sizeof(Settings) == 12);
}
