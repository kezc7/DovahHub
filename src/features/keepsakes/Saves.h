#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/CoSave.h"

// Keepsakes' co-save (DKS-5): SKSE's serialization under the id 'DKSK', one record per feature, each with its own
// version (src/core/CoSave.h has the byte format). Features register at SKSEPlugin_Load; the placed objects' table
// lives here because every feature places things.
namespace keepsakes::saves
{
    struct Section
    {
        std::uint32_t                                           type;     // the record's four characters
        std::uint32_t                                           version;  // what Write writes
        std::function<std::vector<std::uint8_t>()>              write;    // game thread (SKSE's save); empty for a retired record
        std::function<bool(const std::vector<std::uint8_t>&, std::uint32_t)> read;  // false: unreadable, logged by the caller
        std::function<void()>                                   revert;   // a new game or another save: forget everything
    };

    // SKSEPlugin_Load: the serialization callbacks and the placed table's own section
    void Install();

    // SKSEPlugin_Load, before any save loads
    void Register(Section a_section);

    // the placed objects (game thread)
    cosave::PlacedTable& Placed();

    // called once per save loaded (after every section was read, so a feature can match its records to the world) and
    // once per new game, whether or not the save has Keepsakes data (src/core/SaveCycle.h)
    void OnLoaded(std::function<void()> a_listener);

    // what a feature keeps in memory about the playthrough and not in a section: forgotten with the sections
    void OnForget(std::function<void()> a_forget);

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
    Snapshot    Take();
    std::string PutBack(const Snapshot& a_snapshot);

    // the game's messages (main.cpp): another save is about to load, it loaded (or failed), a new game started
    void BeforeLoad();
    void AfterLoad(bool a_ok);
    void NewGame();
    // this playthrough began with a new game rather than a load (OnLoaded listeners may ask)
    bool IsNewGame();
}
