#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/CoSave.h"

namespace SKSE { class SerializationInterface; }

// Keepsakes' co-save (DKS-5): one record per feature, each with its own version (core/CoSave.h has the byte format).
// DHUB-217: under DovahHub's 'WYFR' (src/FeatureHost.cpp routes them here); a save from before the merge has them under
// Keepsakes' own 'DKSK', read once. Features register at kPostLoad, whether Keepsakes runs or not, so the records load
// and save as data either way; the placed objects' table lives here because every feature places things.
namespace keepsakes::saves
{
    inline constexpr std::uint32_t kLargestRecord = 256u << 20;  // 256 MiB

    struct Section
    {
        std::uint32_t                                           type;     // the record's four characters
        std::uint32_t                                           version;  // what Write writes
        std::function<std::vector<std::uint8_t>()>              write;    // game thread (SKSE's save); empty for a retired record
        std::function<bool(const std::vector<std::uint8_t>&, std::uint32_t)> read;  // false: unreadable, logged by the caller
        std::function<void()>                                   revert;   // a new game or another save: forget everything
        // Background scans populate some sections even in a fresh save.
        bool countsAsHistory = true;
    };

    // kPostLoad, on or off: the placed table's own section
    void Install();

    // kPostLoad, before any save loads, on or off
    void Register(Section a_section);

    // the placed objects (game thread)
    cosave::PlacedTable& Placed();

    // called once per save loaded (after every section was read, so a feature can match its records to the world) and
    // once per new game, whether or not the save has Keepsakes data (src/core/SaveCycle.h). DHUB-217: kept only while
    // Keepsakes runs; off, its records are data and nothing of the world is touched.
    void OnLoaded(std::function<void()> a_listener);

    // what a feature keeps in memory about the playthrough and not in a section: forgotten with the sections. Kept only
    // while Keepsakes runs, as OnLoaded.
    void OnForget(std::function<void()> a_forget);

    // ---- DHUB-217: DovahHub's co-save ('WYFR'), from src/FeatureHost.cpp ----
    // a record tag of Keepsakes'
    bool Owns(std::uint32_t a_type);
    // SKSE's save: every section, while Keepsakes runs or when this save brought Keepsakes records with it. Off and with
    // nothing brought in, nothing is written, so while the old DovahHubKeepsakes.dll is installed its own 'DKSK' chunk is
    // never shadowed by empty records here.
    void Save(SKSE::SerializationInterface* a_intfc);
    // one record, from 'WYFR' or a save's old 'DKSK' chunk. False when it couldn't be read (logged).
    bool ReadRecord(std::uint32_t a_type, std::uint32_t a_version, const std::vector<std::uint8_t>& a_bytes);
    // after the records: the placed table matched to this save's load order, and the load marked as having Keepsakes'
    // data. Nothing when no record of ours was read since the last revert.
    void FinishLoad(const SKSE::SerializationInterface* a_intfc);
    // a record of Keepsakes' was read since the last revert
    bool ReadAny();
    // SKSE's revert: everything forgotten
    void Revert();

    // Every record as it stands, and put back (DKS-23: the self-test takes one before it starts and puts it back when it
    // ends). Game thread. PutBack reads each record over what the feature holds, then runs the "loaded" listeners again;
    // it answers the records that couldn't be read back ("" when all were).
    struct Snapshot
    {
        struct Record
        {
            std::uint32_t             type, version;
            std::vector<std::uint8_t> bytes;
        };
        std::vector<Record> records;
    };
    // When both owners wrote this save, DKSK was the active one. Try its entire table against
    // the reset sections before applying any WYFR data. Never mix IDs from two histories.
    inline bool TryStandalone(const std::vector<Section>& a_sections, const Snapshot& a_old)
    {
        bool changed = false;
        for (const auto& section : a_sections) {
            if (!section.write) continue;  // retired
            const auto& records = a_old.records;
            const auto it = std::ranges::find(records, section.type, &Snapshot::Record::type);
            const auto empty = section.countsAsHistory && !changed ? section.write() : std::vector<std::uint8_t>{};
            if (it == records.end() || std::ranges::count(records, section.type, &Snapshot::Record::type) != 1 ||
                it->version > section.version || it->bytes.size() > kLargestRecord || !section.read(it->bytes, it->version)) {
                for (const auto& item : a_sections) item.revert();
                return false;
            }
            if (section.countsAsHistory && !changed && section.write() != empty) changed = true;
        }
        if (!changed) {
            for (const auto& item : a_sections) item.revert();
        }
        return changed;
    }
    bool ReadMixed(const Snapshot& a_old, const Snapshot& a_hub);
    Snapshot    Take();
    std::string PutBack(const Snapshot& a_snapshot);

    // the game's messages (main.cpp): another save is about to load, it loaded (or failed), a new game started
    void BeforeLoad();
    void AfterLoad(bool a_ok);
    void NewGame();
    // this playthrough began with a new game rather than a load (OnLoaded listeners may ask)
    bool IsNewGame();
}
