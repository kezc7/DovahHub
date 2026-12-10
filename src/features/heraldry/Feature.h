#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

// DHUB-215: the Heraldry feature's start and its save messages, called by DovahHub (src/FeatureHost.cpp) in place of
// DovahHeraldry's own SKSEPlugin_Load and message listener. Its co-save records are in Herald.h (OnSave, LoadRecord,
// FinishLoad, Revert), and load and save whether it runs or not.
namespace dovah::Herald::Feature
{
    // kPostLoad, once: whether it runs this session (Settings > Features, and no old DovahHeraldry.dll). From then on
    // DovahHeraldry_RequestApi answers only while it does.
    void Decide(bool a_on);
    [[nodiscard]] bool Decided() noexcept;
    [[nodiscard]] bool On() noexcept;

    // kDataLoaded, once, when on: what DovahHeraldry's kDataLoaded did. The settings file is DovahHub-Heraldry.ini.
    void Start(const std::filesystem::path& a_ini);
    [[nodiscard]] bool Started() noexcept;

    // The save messages, as DovahHeraldry handled them. a_loaded: kPostLoadGame's data (false after a failed load).
    void OnPostLoadGame(bool a_loaded);
    void OnNewGame();

    // DovahHub's own pictures of arms (the Family page, its gallery): told in-process when someone's arms change, as
    // DovahHub's listener on "DovahHeraldry" was. Game thread.
    void OnArmsChanged(void (*a_callback)());
    void ArmsChanged();

    // DHUB-217: Keepsakes' plaques, told in-process when a texture of arms is ready (kMsgTextureReady's JSON), as its
    // listener on "DovahHeraldry" was. The thread the texture finished on.
    void OnTextureReady(void (*a_callback)(const std::string&));
    void TextureReady(const std::string& a_json);

    // DovahHub's family changed (kMsgFamilyChanged), told in-process: DovahHeraldry listened to "DovahHub" for it.
    void FamilyChanged();

    // DovahHeraldry.esp's DovahHeraldry_Enabled (0x813): the forge shows Heraldry's recipes only while it is 1. Set at
    // each load and new game, on or off. Game thread.
    void SetForgeGlobal(bool a_on);
}
