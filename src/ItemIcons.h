#pragma once
// DHUB-195: An add-on page's item icons: each form key answered with its category and finer kind. (src/ItemIcons.cpp).

namespace DovahHub::ItemIcons
{
    // Page: {token, keys} (at most 200), answered with dovahhubItemIconReply on the game thread.
    void OnWebItemIcon(const char* a_payload);
}
