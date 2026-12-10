#pragma once
// DHUB-213 (merge cut 1): the features built into DovahHub, at run time. Their switches are read once, at kPostLoad,
// from DovahHub.ini [Features] (src/Features.h); a feature that is off installs nothing: no hooks, no event sinks, no
// per-frame work, no tab and no API. Its co-save records still load and save as data, so turning it back on finds them
// where they were. Today: Damage (src/features/damage), with its "Show damage numbers" sub-switch, and (DHUB-214) the list
// of mod menus (src/features/menu, DovahMenu), and (DHUB-215) Heraldry (src/features/heraldry, DovahHeraldry), and
// (DHUB-217) Keepsakes (src/features/keepsakes, DovahHub Keepsakes), off by default.

#include "Features.h"
#include "api/DovahDamage_API.h"

#include <cstdint>
#include <string>

namespace DovahHub::FeatureHost
{
    // kPostLoad: every plugin is loaded. Reads the switches, keeps a feature off whose old DLL is loaded, and puts its
    // settings file beside DovahHub.ini (copied once from the old one).
    void OnPostLoad();
    // kDataLoaded: starts the features that run this session.
    void OnDataLoaded();
    // DHUB-214: the list of mod menus (src/features/menu), started by OnDataLoaded: after Magelight is known.
    void StartMenu();
    // DHUB-215: Heraldry (src/features/heraldry), started by OnDataLoaded
    void StartHeraldry();
    // DHUB-217: Keepsakes (src/features/keepsakes), started by OnDataLoaded
    void StartKeepsakes();

    // kPreLoadGame's message, before its phase runs: the save's name, as SKSE passes it.
    void NotePreLoadSave(const void* a_data, std::uint32_t a_length);
    // The save phases (hub/Lifecycle.inc).
    void OnPreLoadGame();
    void OnNewGame();
    void OnPostLoadGame(bool a_loaded);  // a_loaded: kPostLoadGame's result

    // DovahHub's co-save callbacks: the features' records under 'WYFR'. Load answers true for a record it took.
    void Save(SKSE::SerializationInterface* a_intfc);
    bool Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_version, std::uint32_t a_length);
    // After DovahHub's load loop: a save from before the merge has its old chunks (DDMG, DHER, DKSK) read now, if 'WYFR'
    // had no record of that feature.
    void FinishLoad(SKSE::SerializationInterface* a_intfc);
    void Revert();

    // What runs this session (any thread, after kPostLoad).
    Features::Running Running();
    bool DamageRunning();

    // DovahDamage's v2 table: in-process while Damage runs; while the old DovahDamage.dll is what's installed, that
    // DLL's; else nullptr.
    const DOVAHDAMAGE_API::DovahDamageApi2* DamageApi2();

    // Settings > Features, for the page: {"damage":..,"damageNumbers":..,"menu":..,"heraldry":..,"running":{..},"note":"..",
    // "menuNote":"..","heraldryNote":".."}.
    std::string PageJson(const Features::Switches& a_chosen);
}
