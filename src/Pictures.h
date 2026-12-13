#pragma once
// DHUB-195: A picture the page asks for (a portrait or a map), read on the shared workers and sent to the page as a data URL. (src/Pictures.cpp).

#include <functional>

namespace DovahHub::Pictures
{
    // Same picture reader, with the reply sent to the caller's view on the game thread.
    void RequestImage(const char* a_payload, std::function<void(const char*)> a_reply);

    // Page: {path} for a picture under portraits/, maps/, story-photos/ or keepsakes/ (DHUB-239: all in
    // SKSE/Plugins/DovahHub/pictures); answered with dovahhubImageData.
    void OnWebGetImage(const char* a_payload);
}
