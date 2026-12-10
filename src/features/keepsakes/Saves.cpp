#include "pch.h"

#include "Saves.h"

#include "core/SaveCycle.h"

namespace keepsakes::saves
{
    namespace
    {
        constexpr std::uint32_t kUniqueId = 'DKSK';
        constexpr std::uint32_t kPlacedRecord = 'PLCD';
        constexpr std::uint32_t kLargestRecord = 256u << 20;  // 256 MiB

        std::vector<Section>&               Sections() { static std::vector<Section> s; return s; }
        savecycle::Cycle&                   Cycle() { static savecycle::Cycle c; return c; }
        cosave::PlacedTable                 g_placed;

        std::string Tag(std::uint32_t a_type)
        {
            std::string t;
            for (int i = 3; i >= 0; --i) t += static_cast<char>((a_type >> (8 * i)) & 0xFF);
            return t;
        }

        void OnSave(SKSE::SerializationInterface* a_intfc)
        {
            for (const auto& section : Sections()) {
                if (!section.write) continue;  // a retired record (DKS-70: MLBX): read from old saves, never written
                const auto bytes = section.write();
                if (!a_intfc->OpenRecord(section.type, section.version) ||
                    !a_intfc->WriteRecordData(bytes.data(), static_cast<std::uint32_t>(bytes.size())))
                    logger::error("Co-save: could not write {}", Tag(section.type));
            }
        }

        void Revert(SKSE::SerializationInterface*) { Cycle().Forget(); }

        // a placed reference that no longer exists (deleted by the player with the console, or another mod) leaves
        // the table; a moved form ID (a plugin's load order changed) follows
        void CheckPlaced(SKSE::SerializationInterface* a_intfc)
        {
            std::vector<std::uint32_t> gone;
            for (auto& item : g_placed.items) {
                std::uint32_t now = 0;
                if (!a_intfc->ResolveFormID(item.ref, now) || !RE::TESForm::LookupByID<RE::TESObjectREFR>(now)) {
                    gone.push_back(item.id);
                    continue;
                }
                item.ref = now;
            }
            for (const auto id : gone) g_placed.Remove(id);
            if (!gone.empty()) logger::warn("Co-save: {} placed object{} no longer in the world, forgotten", gone.size(), gone.size() == 1 ? "" : "s");
        }

        void OnLoad(SKSE::SerializationInterface* a_intfc)
        {
            std::uint32_t type, version, length;
            while (a_intfc->GetNextRecordInfo(type, version, length)) {
                // DKS-39: a broken header could ask for gigabytes; no record Keepsakes writes comes near this
                if (length > kLargestRecord) {
                    logger::error("Co-save: {} says it holds {} bytes, more than Keepsakes ever writes; skipped", Tag(type), length);
                    continue;
                }
                std::vector<std::uint8_t> bytes(length);
                if (length && a_intfc->ReadRecordData(bytes.data(), length) != length) {
                    logger::error("Co-save: {} is cut short", Tag(type));
                    continue;
                }
                const auto it = std::ranges::find(Sections(), type, &Section::type);
                if (it == Sections().end()) {
                    logger::warn("Co-save: skipped a record this version doesn't know ({} v{}): a newer Keepsakes wrote it", Tag(type), version);
                    continue;
                }
                if (version > it->version) {
                    logger::warn("Co-save: skipped {} v{}: this Keepsakes reads up to v{} (a newer one wrote it)", Tag(type), version, it->version);
                    continue;
                }
                if (!it->read(bytes, version)) logger::error("Co-save: {} v{} could not be read; that feature starts empty in this save", Tag(type), version);
            }
            CheckPlaced(a_intfc);
            Cycle().CoSaveRead();
            logger::info("Co-save: loaded, {} placed object{}", g_placed.items.size(), g_placed.items.size() == 1 ? "" : "s");
        }
    }

    void Register(Section a_section) { Sections().push_back(std::move(a_section)); }

    cosave::PlacedTable& Placed() { return g_placed; }

    void OnLoaded(std::function<void()> a_listener) { Cycle().OnReady(std::move(a_listener)); }

    void OnForget(std::function<void()> a_forget) { Cycle().OnForget(std::move(a_forget)); }

    void BeforeLoad()
    {
        logger::info("Co-save: another save is loading; everything of the last one forgotten");
        Cycle().Forget();
    }

    void AfterLoad(bool a_ok)
    {
        Cycle().Loaded(a_ok);
        if (!a_ok) logger::warn("Co-save: the game says the load failed; Keepsakes stays idle until the next load");
        else if (!Cycle().HadCoSave()) logger::info("Co-save: no Keepsakes data in this save; starting empty");
    }

    bool IsNewGame() { return Cycle().IsNewGame(); }

    Snapshot Take()
    {
        Snapshot s;
        for (const auto& section : Sections())
            if (section.write) s.records.push_back({ section.type, section.version, section.write() });
        return s;
    }

    std::string PutBack(const Snapshot& a_snapshot)
    {
        std::string failed;
        for (const auto& record : a_snapshot.records) {
            const auto it = std::ranges::find(Sections(), record.type, &Section::type);
            if (it == Sections().end() || !it->read(record.bytes, record.version)) failed += (failed.empty() ? "" : ", ") + Tag(record.type);
        }
        logger::info("Co-save: every record put back as it was{}", failed.empty() ? "" : " except " + failed);
        Cycle().Again();
        return failed;
    }

    void NewGame()
    {
        logger::info("Co-save: a new game; starting empty");
        Cycle().NewGame();
    }

    void Install()
    {
        Cycle().OnForget([] {
            for (const auto& section : Sections()) section.revert();
        });
        Register({ kPlacedRecord, cosave::PlacedTable::kVersion, [] { return g_placed.Write(); },
            [](const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version) {
                auto table = cosave::PlacedTable::Read(a_bytes, a_version);
                if (!table) return false;
                g_placed = std::move(*table);
                return true;
            },
            [] { g_placed = {}; } });
        if (auto* serialization = SKSE::GetSerializationInterface()) {
            serialization->SetUniqueID(kUniqueId);
            serialization->SetSaveCallback(OnSave);
            serialization->SetLoadCallback(OnLoad);
            serialization->SetRevertCallback(Revert);
        }
    }
}
