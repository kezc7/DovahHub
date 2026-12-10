#include "core/Threads.h"

#include <algorithm>

namespace keepsakes::mail
{
    std::string_view BoxName(Box a_box)
    {
        switch (a_box) {
        case Box::Inbox: return "inbox";
        case Box::Waiting: return "waiting";
        case Box::Sent: return "sent";
        }
        return "inbox";
    }

    std::string ThreadId(const ThreadRow& a_row) { return a_row.with.empty() ? "name:" + a_row.name : a_row.with; }

    std::vector<Thread> Threads(const std::vector<ThreadRow>& a_rows)
    {
        std::vector<Thread> out;
        for (const auto& row : a_rows) {
            const auto id = ThreadId(row);
            auto       it = std::ranges::find(out, id, &Thread::id);
            if (it == out.end()) {
                out.push_back({ id, row.name });
                it = out.end() - 1;
            }
            ++it->letters;
            if (row.unread) ++it->unread;
            if (row.box == Box::Waiting) ++it->waiting;
            if (row.box == Box::Sent) ++it->sent;
        }
        std::ranges::stable_sort(out, [](const Thread& a, const Thread& b) { return a.name < b.name; });
        return out;
    }
}
