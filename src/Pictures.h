#pragma once
// DHUB-195: A picture the page asks for (a portrait or a map), read on the shared workers and sent to the page as a data URL. (src/Pictures.cpp).

namespace DovahHub::Pictures
{
    // Page: {path} for a picture under portraits/ or maps/; answered with dovahhubImageData.
    void OnWebGetImage(const char* a_payload);
}
