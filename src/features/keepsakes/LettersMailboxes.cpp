#include "pch.h"
#include "Plugin.h"

#include "Letters.h"
#include "LettersShared.h"
#include "GameThread.h"
#include "Hub.h"
#include "Placement.h"
#include "Saves.h"
#include "core/CoSave.h"

// Letters: the mailboxes are gone (DKS-70). Every letter comes by courier, and the player's own letters go with the
// courier as soon as they're sealed. Keepsakes' mailboxes, beside the inns (DKS-24) and at home (DKS-25), stood next to
// other mods' (Skald's Mail) and read as a bug. A save from before keeps them in the placed table and in record MLBX:
// after it loads, every one is taken down, the record is read and dropped (never written again), and the player's
// sealed letters still in the pack go on the road. A letter that was waiting in a home mailbox was never anywhere but
// in the queue, so it comes with the next courier.
namespace keepsakes::letters::detail
{
    namespace
    {
        constexpr std::uint32_t kMailboxRecord = 'MLBX';
        constexpr std::uint32_t kMailboxVersion = 2;  // the last version written (0.1.30)

        std::size_t g_oldRecord = 0;  // an old save's MLBX record was read (its bytes), dropped

        void TakeDownMailboxes()
        {
            std::vector<cosave::Placed> boxes;
            for (const auto& p : saves::Placed().items)
                if (p.kind == cosave::Kind::Mailbox) boxes.push_back(p);
            for (const auto& p : boxes) {
                if (auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(p.ref)) placement::Remove(ref, "a Keepsakes mailbox (mailboxes are gone: letters come by courier)");
                saves::Placed().Remove(p.id);
            }
            const auto posted = PostSealed("on load: mailboxes are gone, sealed letters go with the courier");
            if (!boxes.empty() || g_oldRecord || posted)
                logger::info("Letters: mailboxes are gone (DKS-70): {} taken down, the old mailbox record {}, {} sealed letter{} posted", boxes.size(),
                    g_oldRecord ? "dropped" : "not in this save", posted, posted == 1 ? "" : "s");
            g_oldRecord = 0;
        }
    }

    void RegisterMailboxes()
    {
        // read so an old save's record isn't taken for a newer Keepsakes' (Saves.cpp), and never written again
        saves::Register({ kMailboxRecord, kMailboxVersion, {},
            [](const std::vector<std::uint8_t>& a_bytes, std::uint32_t) {
                g_oldRecord = a_bytes.size() + 1;
                return true;
            },
            [] { g_oldRecord = 0; } });
        saves::OnLoaded(TakeDownMailboxes);
    }

    void InstallMailboxes() {}
}
