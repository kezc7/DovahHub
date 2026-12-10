#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The Letters tab by correspondent (DKS-55): every letter, received, sent or still on its way, belongs to the person it
// is with, and the page groups them. Pure: the plugin fills a row for each letter it lists.
namespace keepsakes::mail
{
    enum class Box : std::uint8_t
    {
        Inbox = 0,  // received: read, in the pack, or with the courier
        Waiting,    // still on its way to the player
        Sent,       // the player's own: sealed, on its way, delivered or back
    };
    std::string_view BoxName(Box a_box);  // "inbox", "waiting", "sent": the page's filter

    struct ThreadRow
    {
        std::string with;      // the person's FormKey, "" for a role (the steward of Whiterun, the courier)
        std::string name;      // as the player knows them
        Box         box = Box::Inbox;
        bool        unread = false;
    };

    struct Thread
    {
        std::string   id;      // the person's FormKey, else "name:<name>"
        std::string   name;
        std::uint32_t letters = 0, unread = 0, waiting = 0, sent = 0;
    };

    // a row's thread id: the person's key, or their name for a role
    std::string ThreadId(const ThreadRow& a_row);

    // one thread a person, in the order of their names
    std::vector<Thread> Threads(const std::vector<ThreadRow>& a_rows);
}
