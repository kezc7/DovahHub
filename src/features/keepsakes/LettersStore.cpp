#include "pch.h"
#include "Plugin.h"

#include "Letters.h"
#include "LettersShared.h"
#include "GameThread.h"
#include <chrono>
#include <map>
#include <thread>
#include "Bounties.h"
#include "Hub.h"
#include "Reading.h"
#include "Records.h"
#include "Saves.h"
#include "SelfTest.h"
#include "Util.h"
#include "core/Forms.h"
#include "core/GameDate.h"
#include "core/LetterText.h"
#include "core/Localization.h"
#include "core/Mail.h"
#include "core/Outbox.h"
#include "core/Senders.h"

// Letters: the records (the queue, the player's own letters, what the triggers watch) and their co-save sections.
namespace keepsakes::letters::detail
{
    mail::Mail        g_mail;
    mail::Outbox      g_outbox;
    Watch             g_watch;
    std::atomic<bool> g_ready{ false };

    void Log(const mail::Letter& a_letter, std::string_view a_what)
    {
        logger::info("Letters: {} ({} from {}, about {}): {}", a_what, mail::Name(a_letter.trigger), a_letter.fromName, a_letter.subject.empty() ? "-" : a_letter.subject,
            a_letter.key);
    }

    void Queue(mail::Letter a_letter)
    {
        if (!hub::Current().letters) {
            Log(a_letter, "not queued (letters are off)");
            return;
        }
        // DKS-71: one letter a week from each writer (answers to the player's own letters aside)
        if (mail::Capped(a_letter) && mail::OverWeeklyCap(g_mail.All(), a_letter.from, util::Now())) {
            Log(a_letter, std::format("not queued ({} wrote this week)", a_letter.fromName));
            return;
        }
        const auto copy = a_letter;
        if (const auto* queued = g_mail.Queue(std::move(a_letter), util::Now())) Log(*queued, std::format("queued, {} waiting", g_mail.Waiting()));
        else Log(copy, "not queued (already written)");
        for (const auto& d : g_mail.dropped) Log(d, "dropped (too many waiting)");
        hub::Refresh();
    }

    std::vector<std::uint8_t> WriteWatch()
    {
        cosave::Writer w;
        w.Str(g_watch.spouse);
        w.U32(static_cast<std::uint32_t>(g_watch.children.size()));
        for (const auto& c : g_watch.children) w.Str(c);
        w.F64(g_watch.together);
        w.F64(g_watch.snapshot);
        w.U32(static_cast<std::uint32_t>(g_watch.ranks.size()));
        for (const auto& [key, rank] : g_watch.ranks) {
            w.Str(key);
            w.U32(static_cast<std::uint32_t>(rank));
        }
        return w.Bytes();
    }

    bool ReadWatch(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version == 0 || a_version > kWatchVersion) return false;
        cosave::Reader r(a_bytes);
        Watch          w;
        std::uint32_t  count = 0;
        if (!r.Str(w.spouse) || !r.U32(count) || count > 100) return false;
        w.children.resize(count);
        for (auto& c : w.children)
            if (!r.Str(c)) return false;
        if (!r.F64(w.together) || !r.F64(w.snapshot) || !r.U32(count) || count > 10000) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            std::string   key;
            std::uint32_t rank;
            if (!r.Str(key) || !r.U32(rank)) return false;
            w.ranks[key] = static_cast<std::int32_t>(rank);
        }
        g_watch = std::move(w);
        return true;
    }

    void RegisterRecords()
    {
        saves::Register({ kRecord, mail::Mail::kVersion, [] { return g_mail.Write(); },
            [](const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version) { return g_mail.Read(a_bytes, a_version); },
            [] {
                g_mail.Clear();
                reading::ClearTexts();  // no page of the last save survives a load or a new game
                g_ready = false;
            } });
        saves::Register({ kWatchRecord, kWatchVersion, WriteWatch, ReadWatch, [] { g_watch = {}; }, false });  // daily snapshot
        saves::Register({ kOutboxRecord, mail::Outbox::kVersion, [] { return g_outbox.Write(); },
            [](const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version) { return g_outbox.Read(a_bytes, a_version); },
            [] { g_outbox.Clear(); } });
        RegisterMailboxes();
    }
}
