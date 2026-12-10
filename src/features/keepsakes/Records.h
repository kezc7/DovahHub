#pragma once

// DovahHubKeepsakes.esp's forms in the game (src/core/Forms.h has their IDs)
namespace keepsakes::records
{
    // kDataLoaded: find the plugin and check its version. Logs what it finds; false when the plugin is missing or older
    // than this DLL expects (the features that need its forms then stay off and say so in the log).
    bool Check();

    // true once Check found the plugin and the version this DLL was built with
    bool Ready();

    // a form of ours by its local ID, or nullptr
    RE::TESForm* Form(std::uint32_t a_local);

    // Our forms' names in the language (the plugin's are English: the catalogue keys). At data load and whenever the
    // shown language changes; game thread.
    void ApplyNames(std::string_view a_language);
}
